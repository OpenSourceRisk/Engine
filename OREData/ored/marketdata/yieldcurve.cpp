/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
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

#include <ored/utilities/currencyparser.hpp>
#include <ored/marketdata/defaultcurve.hpp>
#include <ored/marketdata/fittedbondcurvehelpermarket.hpp>
#include <ored/marketdata/inflationcurve.hpp>
#include <ored/marketdata/marketdatumparser.hpp>
#include <ored/marketdata/yieldcurve.hpp>
#include <ored/portfolio/bond.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/envelope.hpp>
#include <ored/portfolio/referencedata.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/utilities/wildcard.hpp>

#include <qle/indexes/ibor/brlcdi.hpp>
#include <qle/math/logquadraticinterpolation.hpp>
#include <qle/math/quadraticinterpolation.hpp>
#include <qle/quotes/compositevectorquote.hpp>
#include <qle/quotes/derivedquote.hpp>
#include <qle/termstructures/averageoisratehelper.hpp>
#include <qle/termstructures/basistwoswaphelper.hpp>
#include <qle/termstructures/bondyieldshiftedcurvetermstructure.hpp>
#include <qle/termstructures/brlcdiratehelper.hpp>
#include <qle/termstructures/crossccybasismtmresetswaphelper.hpp>
#include <qle/termstructures/crossccybasisswaphelper.hpp>
#include <qle/termstructures/crossccyfixfloatmtmresetswaphelper.hpp>
#include <qle/termstructures/crossccyfixfloatswaphelper.hpp>
#include <qle/termstructures/discountratiomodifiedcurve.hpp>
#include <qle/termstructures/iborfallbackcurve.hpp>
#include <qle/termstructures/immfraratehelper.hpp>
#include <qle/termstructures/iterativebootstrap.hpp>
#include <qle/termstructures/oisratehelper.hpp>
#include <qle/termstructures/subperiodsswaphelper.hpp>
#include <qle/termstructures/tenorbasisswaphelper.hpp>
#include <qle/termstructures/weightedyieldtermstructure.hpp>
#include <qle/termstructures/yieldplusdefaultyieldtermstructure.hpp>
#include <qle/utilities/localiborcouponsettings.hpp>

#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/currencies/exchangeratemanager.hpp>
#include <ql/indexes/ibor/all.hpp>
#include <ql/math/functional.hpp>
#include <ql/math/interpolations/backwardflatinterpolation.hpp>
#include <ql/math/interpolations/convexmonotoneinterpolation.hpp>
#include <ql/math/interpolations/mixedinterpolation.hpp>
#include <ql/math/randomnumbers/haltonrsg.hpp>
#include <ql/pricingengines/bond/bondfunctions.hpp>
#include <ql/pricingengines/bond/discountingbondengine.hpp>
#include <ql/quotes/derivedquote.hpp>
#include <ql/quotes/compositequote.hpp>
#include <ql/termstructures/yield/bondhelpers.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/termstructures/yield/nonlinearfittingmethods.hpp>
#include <ql/termstructures/yield/oisratehelper.hpp>
#include <ql/termstructures/yield/piecewiseyieldcurve.hpp>
#include <ql/termstructures/yield/piecewisezerospreadedtermstructure.hpp>
#include <ql/termstructures/yield/ratehelpers.hpp>
#include <ql/time/daycounters/actual360.hpp>
#include <ql/time/daycounters/actualactual.hpp>
#include <ql/time/imm.hpp>
#include <ql/utilities/null_deleter.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

namespace {

// Helper function to return the key required to look up the map in the YieldCurve ctor
string yieldCurveKey(const Currency& curveCcy, const string& curveID) {
    return YieldCurveSpec(curveCcy.code(), curveID).name();
}

// Helper function to return the key required to look up the required inflation curve handles map
string inflationCurveKey(const string& inflationIndex, const string& curveID) {
    ore::data::InflationCurveSpec tempSpec(inflationIndex, curveID);
    return tempSpec.name();
}

bool usesMmFuturePillarDate(const YieldCurveSegment::PillarChoice c) {
    return c == YieldCurveSegment::PillarChoice::MaturityDate ||
           c == YieldCurveSegment::PillarChoice::LastRelevantDate ||
           c == YieldCurveSegment::PillarChoice::StartDateAndMaturityDate ||
           c == YieldCurveSegment::PillarChoice::StartDateAndLastRelevantDate;
}

// Helper function to determine main pillar date in RateHelperData
QuantLib::Date mainPillarDate(YieldCurveSegment::PillarChoice c, const QuantLib::Date& rateHelperPillarDate) {
    if (c == YieldCurveSegment::PillarChoice::NoPillar)
        return Date();
    return rateHelperPillarDate;
}

// Helper function to determine add pillar dates in RateHelperData
std::set<QuantLib::Date> additionalPillarDates(YieldCurveSegment::PillarChoice c,
                                               const QuantLib::Date& rateHelperStartDate = {}) {
    if (c == YieldCurveSegment::PillarChoice::StartDateAndMaturityDate ||
        c == YieldCurveSegment::PillarChoice::StartDateAndLastRelevantDate)
        return {rateHelperStartDate};
    return {};
}

YieldTermStructure::Extrapolation getExtrapolation(YieldCurve::ExtrapolationMethod extrapolationMethod) {
    if (extrapolationMethod == YieldCurve::ExtrapolationMethod::ContinuousForward)
        return YieldTermStructure::Extrapolation::ContinuousForward;
    else if (extrapolationMethod == YieldCurve::ExtrapolationMethod::DiscreteForward)
        return YieldTermStructure::Extrapolation::DiscreteForward;
    else {
        QL_FAIL("getExtrapolation(): extrapolation (" << static_cast<int>(extrapolationMethod) << ") not handled.");
    }
}

template <template <typename> typename CurveType>
QuantLib::ext::shared_ptr<YieldTermStructure>
buildYieldCurve(YieldCurve::InterpolationMethod interpolationMethod,
                YieldCurve::ExtrapolationMethod extrapolationMethod, const bool excludeT0, Size n,
                const std::vector<Date>& dates, const std::vector<DiscountFactor>& data, const DayCounter& dayCounter) {

    QuantLib::ext::shared_ptr<YieldTermStructure> yieldts;

    auto extrapolation = getExtrapolation(extrapolationMethod);

    switch (interpolationMethod) {
    case YieldCurve::InterpolationMethod::Linear:
        yieldts.reset(
            new CurveType<QuantLib::Linear>(dates, data, dayCounter, QuantLib::Linear(), extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogLinear:
        yieldts.reset(new CurveType<QuantLib::LogLinear>(dates, data, dayCounter, QuantLib::LogLinear(), extrapolation,
                                                         excludeT0));
        break;
    case YieldCurve::InterpolationMethod::NaturalCubic:
        yieldts.reset(new CurveType<QuantLib::Cubic>(
            dates, data, dayCounter, QuantLib::Cubic(CubicInterpolation::Kruger, true), extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::FinancialCubic:
        yieldts.reset(new CurveType<QuantLib::Cubic>(dates, data, dayCounter,
                                                     QuantLib::Cubic(CubicInterpolation::Kruger, true,
                                                                     CubicInterpolation::SecondDerivative, 0.0,
                                                                     CubicInterpolation::FirstDerivative),
                                                     extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::ConvexMonotone:
        yieldts.reset(new CurveType<QuantLib::ConvexMonotone>(dates, data, dayCounter, QuantLib::ConvexMonotone(),
                                                              extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::Quadratic:
        yieldts.reset(new CurveType<QuantExt::Quadratic>(dates, data, dayCounter, QuantExt::Quadratic(1, 0, 1, 0, 1),
                                                         extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogQuadratic:
        yieldts.reset(new CurveType<QuantExt::LogQuadratic>(
            dates, data, dayCounter, QuantExt::LogQuadratic(1, 0, -1, 0, 1), extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::Hermite:
        yieldts.reset(new CurveType<QuantLib::Cubic>(dates, data, dayCounter, Cubic(CubicInterpolation::Parabolic),
                                                     extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::CubicSpline:
        yieldts.reset(new CurveType<QuantLib::Cubic>(dates, data, dayCounter,
                                                     Cubic(CubicInterpolation::Spline, false,
                                                           CubicInterpolation::SecondDerivative, 0.0,
                                                           CubicInterpolation::SecondDerivative, 0.0),
                                                     extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::MonotonicLogMixedLinearCubic:
        yieldts.reset(new CurveType<MonotonicLogMixedLinearCubic>(
            dates, data, dayCounter, MonotonicLogMixedLinearCubic(n), extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::KrugerLogMixedLinearCubic:
        yieldts.reset(new CurveType<KrugerLogMixedLinearCubic>(dates, data, dayCounter, KrugerLogMixedLinearCubic(n),
                                                               extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogMixedLinearCubicNaturalSpline:
        yieldts.reset(new CurveType<LogMixedLinearCubic>(
            dates, data, dayCounter,
            LogMixedLinearCubic(n, MixedInterpolation::ShareRanges, CubicInterpolation::Spline, false,
                                CubicInterpolation::SecondDerivative, 0.0, CubicInterpolation::SecondDerivative, 0.0),
            extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogMixedLinearHermite:
        yieldts.reset(new CurveType<LogMixedLinearCubic>(
            dates, data, dayCounter,
            LogMixedLinearCubic(n, MixedInterpolation::ShareRanges, CubicInterpolation::Parabolic, false,
                                CubicInterpolation::SecondDerivative, 0.0, CubicInterpolation::SecondDerivative, 0.0),
            extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogNaturalCubic:
        yieldts.reset(new CurveType<LogCubic>(dates, data, dayCounter, LogCubic(CubicInterpolation::Kruger, true),
                                              extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogFinancialCubic:
        yieldts.reset(
            new CurveType<LogCubic>(dates, data, dayCounter,
                                    LogCubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative,
                                             0.0, CubicInterpolation::FirstDerivative),
                                    extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::LogCubicSpline:
        yieldts.reset(
            new CurveType<LogCubic>(dates, data, dayCounter,
                                    LogCubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative,
                                             0.0, CubicInterpolation::SecondDerivative, 0.0),
                                    extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::MonotonicLogCubicSpline:
        yieldts.reset(
            new CurveType<LogCubic>(dates, data, dayCounter,
                                    LogCubic(CubicInterpolation::Spline, true, CubicInterpolation::SecondDerivative,
                                             0.0, CubicInterpolation::SecondDerivative, 0.0),
                                    extrapolation, excludeT0));
        break;
    case YieldCurve::InterpolationMethod::BackwardFlat:
        yieldts.reset(new CurveType<QuantLib::BackwardFlat>(dates, data, dayCounter, QuantLib::BackwardFlat(),
                                                            extrapolation, excludeT0));
        break;

    default:
        QL_FAIL("Interpolation method '" << interpolationMethod << "' not recognised.");
    }
    return yieldts;
}

} // namespace

Date YieldCurve::RateHelperData::minPillarDate() const {
    Date result = Date::maxDate();
    if (mainPillarDate != Date())
        result = std::min(result, mainPillarDate);
    std::for_each(addPillarDates.begin(), addPillarDates.end(),
                  [&result](const Date& d) { result = std::min(result, d); });
    return result;
}

Date YieldCurve::RateHelperData::maxPillarDate() const {
    Date result = Date::minDate();
    if (mainPillarDate != Date())
        result = std::max(result, mainPillarDate);
    std::for_each(addPillarDates.begin(), addPillarDates.end(),
                  [&result](const Date& d) { result = std::max(result, d); });
    return result;
}

std::ostream& operator<<(std::ostream& os, YieldCurve::InterpolationVariable v) {
    switch (v) {
    case YieldCurve::InterpolationVariable::Zero:
        return os << "Zero";
    case YieldCurve::InterpolationVariable::Discount:
        return os << "Discount";
    case YieldCurve::InterpolationVariable::Forward:
        return os << "Forward";
    }
    QL_FAIL("Unknown InterpolationVariable");
}

QuantLib::ext::shared_ptr<YieldTermStructure> zerocurve(const vector<Date>& dates, const vector<Rate>& yields,
                                                        const DayCounter& dayCounter,
                                                        YieldCurve::InterpolationMethod interpolationMethod,
                                                        YieldCurve::ExtrapolationMethod extrapolationMethod,
                                                        bool excludeT0, Size n) {
    return buildYieldCurve<InterpolatedZeroCurve>(interpolationMethod, extrapolationMethod, excludeT0, n, dates, yields,
                                                  dayCounter);
}

QuantLib::ext::shared_ptr<YieldTermStructure>
discountcurve(const vector<Date>& dates, const vector<DiscountFactor>& dfs, const DayCounter& dayCounter,
              YieldCurve::InterpolationMethod interpolationMethod, YieldCurve::ExtrapolationMethod extrapolationMethod,
              bool excludeT0, Size n) {
    return buildYieldCurve<InterpolatedDiscountCurve>(interpolationMethod, extrapolationMethod, excludeT0, n, dates,
                                                      dfs, dayCounter);
}

QuantLib::ext::shared_ptr<YieldTermStructure> forwardcurve(const vector<Date>& dates, const vector<Rate>& forwards,
                                                           const DayCounter& dayCounter,
                                                           YieldCurve::InterpolationMethod interpolationMethod,
                                                           YieldCurve::ExtrapolationMethod extrapolationMethod,
                                                           bool excludeT0, Size n) {
    return buildYieldCurve<InterpolatedForwardCurve>(interpolationMethod, extrapolationMethod, excludeT0, n, dates,
                                                     forwards, dayCounter);
}

/* Helper functions
 */
YieldCurve::InterpolationMethod parseYieldCurveInterpolationMethod(const string& s) {
    if (s == "Linear")
        return YieldCurve::InterpolationMethod::Linear;
    else if (s == "LogLinear")
        return YieldCurve::InterpolationMethod::LogLinear;
    else if (s == "NaturalCubic")
        return YieldCurve::InterpolationMethod::NaturalCubic;
    else if (s == "FinancialCubic")
        return YieldCurve::InterpolationMethod::FinancialCubic;
    else if (s == "ConvexMonotone")
        return YieldCurve::InterpolationMethod::ConvexMonotone;
    else if (s == "Quadratic")
        return YieldCurve::InterpolationMethod::Quadratic;
    else if (s == "LogQuadratic")
        return YieldCurve::InterpolationMethod::LogQuadratic;
    else if (s == "LogNaturalCubic")
        return YieldCurve::InterpolationMethod::LogNaturalCubic;
    else if (s == "LogFinancialCubic")
        return YieldCurve::InterpolationMethod::LogFinancialCubic;
    else if (s == "LogCubicSpline")
        return YieldCurve::InterpolationMethod::LogCubicSpline;
    else if (s == "MonotonicLogCubicSpline")
        return YieldCurve::InterpolationMethod::MonotonicLogCubicSpline;
    else if (s == "Hermite")
        return YieldCurve::InterpolationMethod::Hermite;
    else if (s == "CubicSpline")
        return YieldCurve::InterpolationMethod::CubicSpline;
    else if (s == "DefaultLogMixedLinearCubic") // deprecated,for backwards compatibility
        return YieldCurve::InterpolationMethod::KrugerLogMixedLinearCubic;
    else if (s == "MonotonicLogMixedLinearCubic")
        return YieldCurve::InterpolationMethod::MonotonicLogMixedLinearCubic;
    else if (s == "KrugerLogMixedLinearCubic")
        return YieldCurve::InterpolationMethod::KrugerLogMixedLinearCubic;
    else if (s == "LogMixedLinearCubicNaturalSpline")
        return YieldCurve::InterpolationMethod::LogMixedLinearCubicNaturalSpline;
    else if (s == "LogMixedLinearHermite")
        return YieldCurve::InterpolationMethod::LogMixedLinearHermite;
    else if (s == "BackwardFlat")
        return YieldCurve::InterpolationMethod::BackwardFlat;
    else if (s == "NelsonSiegel")
        return YieldCurve::InterpolationMethod::NelsonSiegel;
    else if (s == "Svensson")
        return YieldCurve::InterpolationMethod::Svensson;
    else if (s == "ExponentialSplines")
        return YieldCurve::InterpolationMethod::ExponentialSplines;
    else
        QL_FAIL("Yield curve interpolation method " << s << " not recognized");
};

YieldCurve::InterpolationVariable parseYieldCurveInterpolationVariable(const string& s) {
    if (s == "Zero")
        return YieldCurve::InterpolationVariable::Zero;
    else if (s == "Discount")
        return YieldCurve::InterpolationVariable::Discount;
    else if (s == "Forward")
        return YieldCurve::InterpolationVariable::Forward;
    else
        QL_FAIL("Yield curve interpolation variable " << s << " not recognized");
};

std::ostream& operator<<(std::ostream& out, const YieldCurve::InterpolationMethod m) {
    if (m == YieldCurve::InterpolationMethod::Linear)
        return out << "Linear";
    else if (m == YieldCurve::InterpolationMethod::LogLinear)
        return out << "LogLinear";
    else if (m == YieldCurve::InterpolationMethod::NaturalCubic)
        return out << "NaturalCubic";
    else if (m == YieldCurve::InterpolationMethod::FinancialCubic)
        return out << "FinancialCubic";
    else if (m == YieldCurve::InterpolationMethod::ConvexMonotone)
        return out << "ConvexMonotone";
    else if (m == YieldCurve::InterpolationMethod::ExponentialSplines)
        return out << "ExponentialSplines";
    else if (m == YieldCurve::InterpolationMethod::Quadratic)
        return out << "Quadratic";
    else if (m == YieldCurve::InterpolationMethod::LogQuadratic)
        return out << "LogQuadratic";
    else if (m == YieldCurve::InterpolationMethod::LogNaturalCubic)
        return out << "LogNaturalCubic";
    else if (m == YieldCurve::InterpolationMethod::LogFinancialCubic)
        return out << "LogFinancialCubic";
    else if (m == YieldCurve::InterpolationMethod::LogCubicSpline)
        return out << "LogCubicSpline";
    else if (m == YieldCurve::InterpolationMethod::MonotonicLogCubicSpline)
        return out << "MonotonicLogCubicSpline";
    else if (m == YieldCurve::InterpolationMethod::Hermite)
        return out << "Hermite";
    else if (m == YieldCurve::InterpolationMethod::CubicSpline)
        return out << "CubicSpline";
    else if (m == YieldCurve::InterpolationMethod::MonotonicLogMixedLinearCubic)
        return out << "MonotonicLogMixedLinearCubic";
    else if (m == YieldCurve::InterpolationMethod::KrugerLogMixedLinearCubic)
        return out << "KrugerLogMixedLinearCubic";
    else if (m == YieldCurve::InterpolationMethod::LogMixedLinearCubicNaturalSpline)
        return out << "LogMixedLinearCubicNaturalSpline";
    else if (m == YieldCurve::InterpolationMethod::LogMixedLinearHermite)
        return out << "LogMixedLinearHermite";
    else if (m == YieldCurve::InterpolationMethod::BackwardFlat)
        return out << "BackwardFlat";
    else if (m == YieldCurve::InterpolationMethod::NelsonSiegel)
        return out << "NelsonSiegel";
    else if (m == YieldCurve::InterpolationMethod::Svensson)
        return out << "Svensson";
    else
        QL_FAIL("Yield curve interpolation method " << static_cast<int>(m) << " not recognized");
}

YieldCurve::YieldCurve(Date asof, const std::vector<QuantLib::ext::shared_ptr<YieldCurveSpec>>& curveSpec,
                       const CurveConfigurations& curveConfigs, const Loader& loader,
                       const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& requiredYieldCurves,
                       const map<string, QuantLib::ext::shared_ptr<DefaultCurve>>& requiredDefaultCurves,
                       const map<string, QuantLib::ext::shared_ptr<InflationCurve>>& requiredInflationCurves,
                       const FXTriangulation& fxTriangulation,
                       const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceData,
                       const QuantLib::ext::shared_ptr<IborFallbackConfig>& iborFallbackConfig,
                       const bool preserveQuoteLinkage, const bool buildCalibrationInfo, const Market* market,
                       const bool useAtParCoupons, bool bootstrapAlwaysInitial)
    : asofDate_(asof), curveSpec_(curveSpec), loader_(loader), requiredYieldCurves_(requiredYieldCurves),
      requiredDefaultCurves_(requiredDefaultCurves), requiredInflationCurves_(requiredInflationCurves),
      fxTriangulation_(fxTriangulation), referenceData_(referenceData),
      iborFallbackConfig_(iborFallbackConfig), preserveQuoteLinkage_(preserveQuoteLinkage),
      buildCalibrationInfo_(buildCalibrationInfo), market_(market), useAtParCoupons_(useAtParCoupons),
      bootstrapAlwaysInitial_(bootstrapAlwaysInitial) {

    /* after the curve build is done we have to destroy temp piecewise curves to avoid performance problems in xva
       simulations - this is also why we flatten the piecewise curves (see flattenPiecewiseCurve()) */

    struct CleanUp {
        CleanUp(YieldCurve* c) : c_(c) {}
        ~CleanUp() {
            c_->requiredYieldCurveHandles_.clear();
            c_->requiredInflationCurveHandles_.clear();
            c_->discountCurve_.clear();
            c_->multiCurve_.reset();
            c_->rateHelperData_.clear();
            if (!c_->preserveQuoteLinkage_) {
                c_->fxSpotInfo_.clear();
            }
        }
        YieldCurve* c_;
    } cleanUp(this);

    /* for the duration of the curve build set at par coupon convention */

    LocalIborCouponSettings lset(useAtParCoupons_);

    // copy the required yield curves container to our handle container and add empty handles for the curves to be built

    for (auto const& [k, v] : requiredYieldCurves_) {
        requiredYieldCurveHandles_[k] = RelinkableHandle(v->handle(k).currentLink());
    }

    for (auto const& s : curveSpec) {
        requiredYieldCurveHandles_[s->name()] = QuantLib::RelinkableHandle<YieldTermStructure>();
    }

    // copy the required inflation curves container to our handle container. Unlike YieldCurve, InflationCurve does
    // not expose a term structure handle, so we build a ZeroInflationIndex from its zero inflation term structure.

    for (auto const& [k, v] : requiredInflationCurves_) {
        if (auto zts =
                QuantLib::ext::dynamic_pointer_cast<ZeroInflationTermStructure>(v->inflationTermStructure())) {
            auto index = parseZeroInflationIndex(v->spec().index(), Handle<ZeroInflationTermStructure>(zts));
            requiredInflationCurveHandles_[k] = QuantLib::RelinkableHandle<ZeroInflationIndex>(index);
        }
    }

    // collect the info we need to build the curves

    std::vector<std::string> curveSpecNames;

    for (auto const& cs : curveSpec_) {

        try {

            curveConfig_.push_back(curveConfigs.yieldCurveConfig(cs->curveConfigID()));
            QL_REQUIRE(curveConfig_.back(), "No yield curve configuration found "
                                            "for config ID "
                                                << cs->curveConfigID());
            currency_.push_back(parseCurrency(curveConfig_.back()->currency()));

            /* If discount curve is not the curve being built, look for it in the map that is passed in. */
            string discountCurveID = curveConfig_.back()->discountCurveID();
            if (discountCurveID != curveConfig_.back()->curveID() && !discountCurveID.empty()) {
                discountCurveID = yieldCurveKey(currency_.back(), discountCurveID);
                auto it = requiredYieldCurveHandles_.find(discountCurveID);
                if (it != requiredYieldCurveHandles_.end()) {
                    discountCurve_.push_back(it->second);
                } else {
                    QL_FAIL("The discount curve, " << discountCurveID
                                                   << ", required in the building "
                                                      "of the curve, "
                                                   << cs->name() << ", was not found.");
                }
                discountCurveGiven_.push_back(true);
            } else {
                discountCurve_.push_back(Handle<YieldTermStructure>());
                discountCurveGiven_.push_back(false);
            }

            curveSegments_.push_back(curveConfig_.back()->curveSegments());
            interpolationMethod_.push_back(
                parseYieldCurveInterpolationMethod(curveConfig_.back()->interpolationMethod()));
            interpolationVariable_.push_back(
                parseYieldCurveInterpolationVariable(curveConfig_.back()->interpolationVariable()));
            zeroDayCounter_.push_back(parseDayCounter(curveConfig_.back()->zeroDayCounter()));
            extrapolation_.push_back(curveConfig_.back()->extrapolation());
            extrapolationMethod_.push_back(
                parseYieldCurveExtrapolationMethod(curveConfig_.back()->extrapolationMethod()));
            excludeT0FromInterpolation_.push_back(curveConfig_.back()->excludeT0FromInterpolation());

            curveSpecNames.push_back(cs->name());

        } catch (const std::exception& e) {
            QL_FAIL("yield curve building failed for curve(s) " << boost::join(curveSpecNames, ",") << " on date "
                                                                << io::iso_date(asof) << " while processing "
                                                                << cs->name() << ": " << e.what());
        }
    }

    // prepare containers for handles and calibration info

    p_.resize(curveSpec_.size());
    h_.resize(curveSpec_.size());
    calibrationInfo_.resize(curveSpec_.size());
    rateHelperData_.resize(curveSpec_.size());
    fxSpotInfo_.resize(curveSpec_.size());
    if (preserveQuoteLinkage_) {
        nodeInfo_.resize(curveSpec_.size());
    }

    // build all curves which do not require a bootstrap, collect indices of curves to be bootstrapped
    for (std::size_t index = 0; index < curveSpec_.size(); ++index) {
        try {
            auto type = curveSegments_[index][0]->type();
            if (type == YieldCurveSegment::Type::Discount) {
                DLOG("Building DiscountCurve " << curveSpec_[index]);
                buildDiscountCurve(index);
            } else if (type == YieldCurveSegment::Type::Zero) {
                DLOG("Building ZeroCurve " << curveSpec_[index]);
                buildZeroCurve(index);
            } else if (type == YieldCurveSegment::Type::ZeroSpread) {
                DLOG("Building ZeroSpreadedCurve " << curveSpec_[index]);
                buildZeroSpreadedCurve(index);
            } else if (type == YieldCurveSegment::Type::DiscountRatio) {
                DLOG("Building discount ratio yield curve " << curveSpec_[index]);
                buildDiscountRatioCurve(index, curveConfigs);
            } else if (type == YieldCurveSegment::Type::FittedBond) {
                DLOG("Building FittedBondCurve " << curveSpec_[index]);
                buildFittedBondCurve(index);
            } else if (type == YieldCurveSegment::Type::WeightedAverage) {
                DLOG("Building WeightedAverageCurve " << curveSpec_[index]);
                buildWeightedAverageCurve(index);
            } else if (type == YieldCurveSegment::Type::YieldPlusDefault) {
                DLOG("Building YieldPlusDefaultCurve " << curveSpec_[index]);
                buildYieldPlusDefaultCurve(index);
            } else if (type == YieldCurveSegment::Type::IborFallback) {
                DLOG("Building IborFallbackCurve " << curveSpec_[index]);
                buildIborFallbackCurve(index);
            } else if (type == YieldCurveSegment::Type::BondYieldShifted) {
                DLOG("Building BondYieldShiftedCurve " << curveSpec_[index]);
                buildBondYieldShiftedCurve(index);
            } else {
                bootstrappedCurveIndices_.insert(index);
            }
        } catch (const std::exception& e) {
            QL_FAIL("yield curve building failed for curve(s) " << boost::join(curveSpecNames, ",") << " on date "
                                                                << io::iso_date(asof) << " while processing "
                                                                << curveSpec_[index]->name() << ": " << e.what());
        }
    }

    // check that we either build a single curve or a set of bootstrapped curves
    QL_REQUIRE(curveSpec_.size() == 1 || bootstrappedCurveIndices_.size() == curveSpec_.size(),
        "yield curve building failed for curve(s) " << boost::join(curveSpecNames, ",") << " on date "
        << io::iso_date(asof) << ": expect exactly one curve or a pure set of bootstrapped curves.");

    // build bootstrapped curves
    if (!bootstrappedCurveIndices_.empty()) {
        std::vector<std::string> bootstrapCurveSpecNames;
        for (Size index : bootstrappedCurveIndices_) {
            bootstrapCurveSpecNames.push_back(curveSpec_[index]->name());
        }

        DLOG("Bootstrapping YieldCurves with spec(s) " << boost::join(bootstrapCurveSpecNames, ","));

        try {
            buildBootstrappedCurve();
        } catch (const std::exception& e) {
            QL_FAIL("yield curve building failed for curve(s) "
                    << boost::join(curveSpecNames, ",") << " on date " << io::iso_date(asof) << " while processing "
                    << boost::join(bootstrapCurveSpecNames, ",") << ": " << e.what());
        }
    }

    // build handles, populate calibration info if required

    for (std::size_t index = 0; index < curveSpec_.size(); ++index) {

        h_[index].linkTo(p_[index]);

        try {
            // force calculation so that errors are thrown during the build, not later
            h_[index]->discount(QL_EPSILON);
        } catch (const std::exception& e) {
            QL_FAIL("yield curve building failed for curve(s) " << boost::join(curveSpecNames, ",") << " on date "
                                                                << io::iso_date(asof) << " while processing "
                                                                << curveSpec_[index]->name() << ": " << e.what());
        }

        if (extrapolation_[index]) {
            h_[index]->enableExtrapolation();
        }

        try {

            if (buildCalibrationInfo_) {

                calibrationInfo_[index] = QuantLib::ext::make_shared<YieldCurveCalibrationInfo>();

                // try to get the pillar dates from the report config

                try {
                    ReportConfig rc = effectiveReportConfig(curveConfigs.reportConfigYieldCurves(),
                                                            curveConfig_.back()->reportConfig());
                    std::vector<Date> pillarDates = *rc.pillarDates();
                    if (!pillarDates.empty()) {
                        calibrationInfo_[index]->pillarDates = pillarDates;
                    }
                } catch (...) {
                    DLOG("Report configuration for yield curves not set - using predefined/default pillar dates.");
                }

                // if the report config does not provide pillar dates, extract them from the curve interpolation points

                if (calibrationInfo_[index]->pillarDates.empty()) {
                    std::set<Date> pillarDates;
                    for (auto const& r : rateHelperData_[index]) {
                        if (r.mainPillarDate != Date())
                            pillarDates.insert(r.mainPillarDate);
                        pillarDates.insert(r.addPillarDates.begin(), r.addPillarDates.end());
                    }
                    std::copy(pillarDates.begin(), pillarDates.end(),
                              std::back_inserter(calibrationInfo_[index]->pillarDates));
                }

                // if still empty, use default pillar dates

                if (calibrationInfo_[index]->pillarDates.empty()) {
                    for (auto const& p : YieldCurveCalibrationInfo::defaultPeriods)
                        calibrationInfo_[index]->pillarDates.push_back(asofDate_ + p);
                }

                // populate zero rates, discount factors and times

                for (auto const& d : calibrationInfo_[index]->pillarDates) {
                    calibrationInfo_[index]->zeroRates.push_back(
                        p_[index]->zeroRate(d, zeroDayCounter_[index], Continuous));
                    calibrationInfo_[index]->discountFactors.push_back(p_[index]->discount(d));
                    calibrationInfo_[index]->times.push_back(p_[index]->timeFromReference(d));
                }

                // set dc and ccy

                calibrationInfo_[index]->dayCounter = zeroDayCounter_[index].name();
                calibrationInfo_[index]->currency = currency_[index].code();

                // set rate helper info

                for (auto const& r : rateHelperData_[index]) {
                    std::set<Date> pillarDates;
                    if (r.mainPillarDate != Date())
                        pillarDates.insert(r.mainPillarDate);
                    pillarDates.insert(r.addPillarDates.begin(), r.addPillarDates.end());
                    calibrationInfo_[index]->rateHelperPillarDates.push_back(pillarDates);
                    calibrationInfo_[index]->mdQuoteLabels.push_back(r.mdQuoteLabel);
                    calibrationInfo_[index]->mdQuoteValues.push_back(r.mdQuoteValue);
                    calibrationInfo_[index]->rateHelperTypes.push_back(r.rateHelperType);
                    if (r.cashflowGenerator)
                        calibrationInfo_[index]->rateHelperCashflows.push_back(r.cashflowGenerator());
                    else
                        calibrationInfo_[index]->rateHelperCashflows.push_back({});
                    if (r.quoteErrorGenerator)
                        calibrationInfo_[index]->rateHelperQuoteErrors.push_back(r.quoteErrorGenerator());
                    else
                        calibrationInfo_[index]->rateHelperQuoteErrors.push_back({});
                }
            }

        } catch (const std::exception& e) {
            QL_FAIL("yield curve building failed for curve(s) " << boost::join(curveSpecNames, ",") << " on date "
                                                                << io::iso_date(asof) << " while processing "
                                                                << curveSpec_[index]->name() << ": " << e.what());
        }
    }

    // exit the curve builder

    DLOG("Yield curve building done for specs: " << boost::join(curveSpecNames, ","));
}

#define PWYC(INTVAR, INTMETH, INTINSTANCE)                                                                             \
    {                                                                                                                  \
        typedef PiecewiseYieldCurve<INTVAR, INTMETH, QuantExt::IterativeBootstrap> my_curve_1;                         \
        typedef PiecewiseYieldCurve<INTVAR, INTMETH, QuantLib::GlobalBootstrap> my_curve_2;                            \
        std::vector<QuantLib::ext::shared_ptr<QuantLib::RateHelper>> rh(instruments.size());                           \
        std::transform(instruments.begin(), instruments.end(), rh.begin(),                                             \
                       [](const RateHelperData& d) { return d.rateHelper; });                                          \
        if (globalBootstrap) {                                                                                         \
            auto tmp = QuantLib::ext::make_shared<my_curve_2>(                                                         \
                asofDate_, std::vector<QuantLib::ext::shared_ptr<QuantLib::RateHelper>>{}, zeroDayCounter_[index],     \
                INTINSTANCE, my_curve_2::bootstrap_type(rh, additionalDates, additionalPenalties, accuracy),           \
                extrapolation, excludeT0FromInterpolation_[index]);                                                    \
            yieldts = tmp;                                                                                             \
        } else {                                                                                                       \
            auto tmp = QuantLib::ext::make_shared<my_curve_1>(                                                         \
                asofDate_, rh, zeroDayCounter_[index], INTINSTANCE,                                                    \
                my_curve_1::bootstrap_type(accuracy, globalAccuracy, dontThrow, maxAttempts, maxFactor, minFactor,     \
                                           dontThrowSteps, bootstrapAlwaysInitial_),                                   \
                extrapolation, excludeT0FromInterpolation_[index]);                                                    \
            yieldts = tmp;                                                                                             \
        }                                                                                                              \
        yieldts->enableExtrapolation();                                                                                \
    }

std::pair<QuantLib::ext::shared_ptr<YieldTermStructure>, std::vector<Date>>
YieldCurve::buildPiecewiseCurve(const std::size_t index, const std::size_t mixedInterpolationSize,
                                vector<RateHelperData>& instruments) {

    // Get configuration values for bootstrap
    Real accuracy = curveConfig_[index]->bootstrapConfig().accuracy();
    Real globalAccuracy = curveConfig_[index]->bootstrapConfig().globalAccuracy();
    bool dontThrow = curveConfig_[index]->bootstrapConfig().dontThrow();
    Size maxAttempts = curveConfig_[index]->bootstrapConfig().maxAttempts();
    Real maxFactor = curveConfig_[index]->bootstrapConfig().maxFactor();
    Real minFactor = curveConfig_[index]->bootstrapConfig().minFactor();
    Size dontThrowSteps = curveConfig_[index]->bootstrapConfig().dontThrowSteps();
    bool globalBootstrap = curveConfig_[index]->bootstrapConfig().global();
    Real smoothnessLambda = curveConfig_[index]->bootstrapConfig().smoothnessLambda();

    // populated in PWYC
    std::vector<Date> curvePillarDates;

    // parameters used for global bootstrap
    std::function<std::vector<QuantLib::Date>()> additionalDates;
    std::function<QuantLib::Array(const std::vector<QuantLib::Time>&, const std::vector<QuantLib::Real>&)>
        additionalPenalties;

    if (!globalBootstrap) {

        // Check if iterative bootstrap can be used (if configured) and sort the helpers in that case

        for (auto const& i : instruments) {
            QL_REQUIRE(i.mainPillarDate != Date() && i.addPillarDates.empty(),
                       "global bootstrap required, since there is a helper of type "
                           << i.rateHelperType << " without any or more than one pillar date");
        }
        DLOG("using iterative bootstrap with "<< instruments.size() << " instruments");
        std::sort(instruments.begin(), instruments.end(),
                  [](const RateHelperData& x, const RateHelperData& y) { return x.mainPillarDate < y.mainPillarDate; });
        std::for_each(instruments.begin(), instruments.end(), [&curvePillarDates](const RateHelperData& r) {
            curvePillarDates.push_back(r.rateHelper->pillarDate());
        });

    } else {

        /* set up for global bootstrap:
           - instrument set is empty, rate helpers are passed as additionalHelpers to stay flexible w.r.t. curve pillar dates
           - additionalDates contain all rate helper pillar dates
           - additionalPenalties contain the quote errors and penalties for smoothness (if given) */

        std::set<QuantLib::Date> pillarDates;
        std::for_each(instruments.begin(), instruments.end(), [&pillarDates](const RateHelperData& r) {
            if (r.mainPillarDate != Date())
                pillarDates.insert(r.mainPillarDate);
            pillarDates.insert(r.addPillarDates.begin(), r.addPillarDates.end());
        });

        DLOG("using global bootstrap with " << instruments.size() << " instruments and " << pillarDates.size()
                                               << " curve pillar dates.");
        for(auto const& d: pillarDates) {
            TLOG("using global bootstrap curve pillar date: " << ore::data::to_string(d));
        }

        curvePillarDates = std::vector<QuantLib::Date>(pillarDates.begin(), pillarDates.end());

        additionalDates = [curvePillarDates] { return curvePillarDates; };

        additionalPenalties =
            [instruments, intVar = interpolationVariable_[index],
             smoothnessLambda](const std::vector<QuantLib::Time>& times, const std::vector<QuantLib::Real>& data) {

                // TODO penalty: do we want to include [0,t0] for pillar-only interpolated curves?
                // TODO penalty: support forward rate interpolation

                bool penalty = !close_enough(smoothnessLambda, 0.0);
                Size nForwards = std::max<Size>(2, times.size()) - 2;
                Size nPenalties = penalty ? std::max<Size>(1, nForwards) - 1 : 0;

                Array result(instruments.size() + nPenalties);
                std::transform(instruments.begin(), instruments.end(), result.begin(),
                               [](const RateHelperData& r) { return r.quoteErrorGenerator(); });

                if (penalty) {

                    Array forwards(nForwards);
                    for (Size i = 0; i < nForwards; ++i) {
                        Real d0, d1;
                        switch (intVar) {
                        case InterpolationVariable::Zero:
                            d0 = std::exp(-data[i] * times[i]);
                            d1 = std::exp(-data[i + 1] * times[i + 1]);
                            break;
                        case InterpolationVariable::Discount:
                            d0 = data[i];
                            d1 = data[i + 1];
                            break;
                        case InterpolationVariable::Forward:
                            QL_FAIL("additionalPenalties: interpolation variable Forward is not supported. Use "
                                    "Discount or Zero instead.");
                            break;
                        default:
                            QL_FAIL("additionalPenalties: non-handled interpolation variable ("
                                    << static_cast<int>(intVar) << ")");
                        }
                        forwards[i] = -std::log(d1 / d0) / (times[i + 1] - times[i]);
                    }

                    for (Size i = 0; i < nPenalties; ++i) {
                        result[instruments.size() + i] = smoothnessLambda * (forwards[i + 1] - forwards[i]);
                    }

                }

                return result;
            };
    }

    QuantLib::ext::shared_ptr<YieldTermStructure> yieldts;

    auto extrapolation = getExtrapolation(extrapolationMethod_[index]);

    switch (interpolationVariable_[index]) {

    case InterpolationVariable::Zero:
        switch (interpolationMethod_[index]) {
        case InterpolationMethod::Linear:
            PWYC(ZeroYield, Linear, Linear())
            break;
        case InterpolationMethod::LogLinear:
            PWYC(ZeroYield, LogLinear, LogLinear())
            break;
        case InterpolationMethod::NaturalCubic:
            PWYC(ZeroYield, Cubic, Cubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::FinancialCubic:
            PWYC(ZeroYield, Cubic,
                 Cubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::ConvexMonotone:
            PWYC(ZeroYield, ConvexMonotone, ConvexMonotone())
            break;
        case InterpolationMethod::Hermite:
            PWYC(ZeroYield, Cubic, Cubic(CubicInterpolation::Parabolic))
            break;
        case InterpolationMethod::CubicSpline:
            PWYC(ZeroYield, Cubic,
                 Cubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::Quadratic:
            PWYC(ZeroYield, QuantExt::Quadratic, QuantExt::Quadratic(1, 0, 1, 0, 1))
            break;
        case InterpolationMethod::LogQuadratic:
            PWYC(ZeroYield, QuantExt::LogQuadratic, QuantExt::LogQuadratic(1, 0, -1, 0, 1))
            break;
        case InterpolationMethod::LogNaturalCubic:
            PWYC(ZeroYield, LogCubic, LogCubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::LogFinancialCubic:
            PWYC(ZeroYield, LogCubic,
                 LogCubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::LogCubicSpline:
            PWYC(ZeroYield, LogCubic,
                 LogCubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogCubicSpline:
            PWYC(ZeroYield, LogCubic,
                 LogCubic(CubicInterpolation::Spline, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogMixedLinearCubic:
            PWYC(ZeroYield, MonotonicLogMixedLinearCubic, MonotonicLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::KrugerLogMixedLinearCubic:
            PWYC(ZeroYield, KrugerLogMixedLinearCubic, KrugerLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::LogMixedLinearCubicNaturalSpline:
            PWYC(ZeroYield, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::LogMixedLinearHermite:
            PWYC(ZeroYield, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Parabolic, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::BackwardFlat:
            PWYC(ZeroYield, BackwardFlat, BackwardFlat())
            break;
        default:
            QL_FAIL("Interpolation method '" << interpolationMethod_[index] << "' not recognised.");
        }
        break;

    case InterpolationVariable::Discount:
        switch (interpolationMethod_[index]) {
        case InterpolationMethod::Linear:
            PWYC(Discount, Linear, Linear())
            break;
        case InterpolationMethod::LogLinear:
            PWYC(Discount, LogLinear, LogLinear())
            break;
        case InterpolationMethod::NaturalCubic:
            PWYC(Discount, Cubic, Cubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::FinancialCubic:
            PWYC(Discount, Cubic,
                 Cubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::ConvexMonotone:
            PWYC(Discount, ConvexMonotone, ConvexMonotone())
            break;
        case InterpolationMethod::Hermite:
            PWYC(Discount, Cubic, Cubic(CubicInterpolation::Parabolic))
            break;
        case InterpolationMethod::CubicSpline:
            PWYC(Discount, Cubic,
                 Cubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::Quadratic:
            PWYC(Discount, QuantExt::Quadratic, QuantExt::Quadratic(1, 0, 1, 0, 1))
            break;
        case InterpolationMethod::LogQuadratic:
            PWYC(Discount, QuantExt::LogQuadratic, QuantExt::LogQuadratic(1, 0, -1, 0, 1))
            break;
        case InterpolationMethod::LogNaturalCubic:
            PWYC(Discount, LogCubic, LogCubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::LogFinancialCubic:
            PWYC(Discount, LogCubic,
                 LogCubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::LogCubicSpline:
            PWYC(Discount, LogCubic,
                 LogCubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogCubicSpline:
            PWYC(Discount, LogCubic,
                 LogCubic(CubicInterpolation::Spline, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogMixedLinearCubic:
            PWYC(Discount, MonotonicLogMixedLinearCubic, MonotonicLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::KrugerLogMixedLinearCubic:
            PWYC(Discount, KrugerLogMixedLinearCubic, KrugerLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::LogMixedLinearCubicNaturalSpline:
            PWYC(Discount, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::LogMixedLinearHermite:
            PWYC(Discount, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Parabolic, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::BackwardFlat:
            PWYC(Discount, BackwardFlat, BackwardFlat())
            break;
        default:
            QL_FAIL("Interpolation method '" << interpolationMethod_[index] << "' not recognised.");
        }
        break;

    case InterpolationVariable::Forward:
        switch (interpolationMethod_[index]) {
        case InterpolationMethod::Linear:
            PWYC(ForwardRate, Linear, Linear())
            break;
        case InterpolationMethod::LogLinear:
            PWYC(ForwardRate, LogLinear, LogLinear())
            break;
        case InterpolationMethod::NaturalCubic:
            PWYC(ForwardRate, Cubic, Cubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::FinancialCubic:
            PWYC(ForwardRate, Cubic,
                 Cubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::ConvexMonotone:
            PWYC(ForwardRate, ConvexMonotone, ConvexMonotone())
            break;
        case InterpolationMethod::Hermite:
            PWYC(ForwardRate, Cubic, Cubic(CubicInterpolation::Parabolic))
            break;
        case InterpolationMethod::CubicSpline:
            PWYC(ForwardRate, Cubic,
                 Cubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                       CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::Quadratic:
            PWYC(ForwardRate, QuantExt::Quadratic, QuantExt::Quadratic(1, 0, 1, 0, 1))
            break;
        case InterpolationMethod::LogQuadratic:
            PWYC(ForwardRate, QuantExt::LogQuadratic, QuantExt::LogQuadratic(1, 0, -1, 0, 1))
            break;
        case InterpolationMethod::LogNaturalCubic:
            PWYC(ForwardRate, LogCubic, LogCubic(CubicInterpolation::Kruger, true))
            break;
        case InterpolationMethod::LogFinancialCubic:
            PWYC(ForwardRate, LogCubic,
                 LogCubic(CubicInterpolation::Kruger, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::FirstDerivative))
            break;
        case InterpolationMethod::LogCubicSpline:
            PWYC(ForwardRate, LogCubic,
                 LogCubic(CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogCubicSpline:
            PWYC(ForwardRate, LogCubic,
                 LogCubic(CubicInterpolation::Spline, true, CubicInterpolation::SecondDerivative, 0.0,
                          CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::MonotonicLogMixedLinearCubic:
            PWYC(ForwardRate, MonotonicLogMixedLinearCubic, MonotonicLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::KrugerLogMixedLinearCubic:
            PWYC(ForwardRate, KrugerLogMixedLinearCubic, KrugerLogMixedLinearCubic(mixedInterpolationSize))
            break;
        case InterpolationMethod::LogMixedLinearCubicNaturalSpline:
            PWYC(ForwardRate, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Spline, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::LogMixedLinearHermite:
            PWYC(ForwardRate, LogMixedLinearCubic,
                 LogMixedLinearCubic(mixedInterpolationSize, MixedInterpolation::ShareRanges,
                                     CubicInterpolation::Parabolic, false, CubicInterpolation::SecondDerivative, 0.0,
                                     CubicInterpolation::SecondDerivative, 0.0))
            break;
        case InterpolationMethod::BackwardFlat:
            PWYC(ForwardRate, BackwardFlat, BackwardFlat())
            break;
        default:
            QL_FAIL("Interpolation method '" << interpolationMethod_[index] << "' not recognised.");
        }
        break;

    default:
        QL_FAIL("Interpolation variable not recognised.");
    }

    // save rate helper data if we build calibration info later from that

    if (buildCalibrationInfo_) {

        for (Size i = 0; i < instruments.size(); ++i) {
            rateHelperData_[index].push_back(instruments[i]);
        }
    }

    return std::make_pair(yieldts, curvePillarDates);
}

QuantLib::ext::shared_ptr<YieldTermStructure>
YieldCurve::flattenPiecewiseCurve(const std::size_t index, const QuantLib::ext::shared_ptr<YieldTermStructure>& yieldts,
                                  const std::size_t mixedInterpolationSize, const vector<RateHelperData>& instruments,
                                  const std::vector<Date>& curvePillarDates) {

    // Build fixed zero/discount curve that matches the bootstrapped curve
    // initially, but does NOT react to quote changes: This is a workaround
    // for a QuantLib problem, where a fixed reference date piecewise
    // yield curve reacts to evaluation date changes because the bootstrap
    // helper recompute their start date (because they are relative date
    // helper for deposits, fras, swaps, etc.).

    yieldts->discount(QL_EPSILON); // ensure initialization of instruments

    QL_REQUIRE(!curvePillarDates.empty(), "YieldCurve::flattenPiecewiseCurve: empty curvePillarDates");

    // Extract pillar dates and rates
    vector<Date> dates(curvePillarDates);
    vector<Real> rates;

    dates.insert(dates.begin(), asofDate_);

    // Extract rates for all pillars
    for (auto const& d : dates) {
        if (interpolationVariable_[index] == InterpolationVariable::Discount) {
            rates.push_back(yieldts->discount(d));
        } else if (interpolationVariable_[index] == InterpolationVariable::Zero) {
            // for today extrapolate flat from first future pillar
            rates.push_back(yieldts->zeroRate(std::max(d, curvePillarDates[0]), zeroDayCounter_[index], Continuous));
        } else if (interpolationVariable_[index] == InterpolationVariable::Forward) {
            // for today extrapolate flat from first future pillar
            rates.push_back(yieldts->forwardRate(std::max(d, curvePillarDates[0]), std::max(d, curvePillarDates[0]),
                                                 zeroDayCounter_[index], Continuous));
        }
    }

    DLOG("Building " << (excludeT0FromInterpolation_[index] ? "pillar-only" : "standard") << " curve (variable: "
                     << interpolationVariable_[index] << ") with " << dates.size() << " points");

    // Build the appropriate curve
    QuantLib::ext::shared_ptr<YieldTermStructure> curve;
    if (interpolationVariable_[index] == InterpolationVariable::Zero) {
        curve = zerocurve(dates, rates, zeroDayCounter_[index], interpolationMethod_[index],
                          extrapolationMethod_[index], excludeT0FromInterpolation_[index], mixedInterpolationSize);
    } else if (interpolationVariable_[index] == InterpolationVariable::Discount) {
        curve = discountcurve(dates, rates, zeroDayCounter_[index], interpolationMethod_[index],
                              extrapolationMethod_[index], excludeT0FromInterpolation_[index], mixedInterpolationSize);
    } else if (interpolationVariable_[index] == InterpolationVariable::Forward) {
        curve = forwardcurve(dates, rates, zeroDayCounter_[index], interpolationMethod_[index],
                             extrapolationMethod_[index], excludeT0FromInterpolation_[index], mixedInterpolationSize);
    } else {
        QL_FAIL("Interpolation variable not recognised.");
    }

    if (extrapolation_[index]) {
        curve->enableExtrapolation();
    }

    return curve;
}

void YieldCurve::buildZeroCurve(const std::size_t index) {

    QL_REQUIRE(curveSegments_[index].size() <= 1, "More than one zero curve "
                                                  "segment not supported yet.");
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::Zero,
               "The curve segment is not of type Zero.");

    const QuantLib::ext::shared_ptr<Conventions>& conventions = InstrumentConventions::instance().conventions();

    // Fill a vector of zero quotes.
    vector<QuantLib::ext::shared_ptr<ZeroQuote>> zeroQuotes;
    QuantLib::ext::shared_ptr<DirectYieldCurveSegment> zeroCurveSegment =
        QuantLib::ext::dynamic_pointer_cast<DirectYieldCurveSegment>(curveSegments_[index][0]);
    auto zeroQuoteIDs = zeroCurveSegment->quotes();

    // Extract quote strings for wildcard check
    vector<string> quotes;
    quotes.reserve(zeroQuoteIDs.size());
    std::transform(zeroQuoteIDs.begin(), zeroQuoteIDs.end(), std::back_inserter(quotes),
                   [](const std::pair<string, bool>& pair) { return pair.first; });
    // Check for wildcard pattern
    auto wildcard = getUniqueWildcard(quotes);
    // Get market data using wildcard or traditional path
    std::set<QuantLib::ext::shared_ptr<MarketDatum>> marketData;
    if (wildcard) {
        marketData = loader_.get(*wildcard, asofDate_);
    } else {
        for (Size i = 0; i < zeroQuoteIDs.size(); ++i) {
            ext::shared_ptr<MarketDatum> marketQuote = loader_.get(zeroQuoteIDs[i], asofDate_);
            if (marketQuote)
                marketData.insert(marketQuote);
        }
    }
    // Process market data into zero quotes
    for (const auto& marketQuote : marketData) {
        QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::ZERO,
                   "Market quote not of type zero.");
        QuantLib::ext::shared_ptr<ZeroQuote> zeroQuote = QuantLib::ext::dynamic_pointer_cast<ZeroQuote>(marketQuote);
        // If not using wildcard, verify quote is in config list
        if (!wildcard) {
            auto it = std::find_if(zeroQuoteIDs.begin(), zeroQuoteIDs.end(),
                                   [&](const std::pair<string, bool>& p) { return p.first == marketQuote->name(); });
            if (it == zeroQuoteIDs.end())
                continue;
        }
        zeroQuotes.push_back(zeroQuote);
    }

    // Create the (date, zero) pairs.
    map<Date, Rate> data;
    map<Date, string> quoteLabel;
    QuantLib::ext::shared_ptr<Convention> convention = conventions->get(curveSegments_[index][0]->conventionsID());
    QL_REQUIRE(convention, "No conventions found with ID: " << curveSegments_[index][0]->conventionsID());
    QL_REQUIRE(convention->type() == Convention::Type::Zero, "Conventions ID does not give zero rate conventions.");
    QuantLib::ext::shared_ptr<ZeroRateConvention> zeroConvention =
        QuantLib::ext::dynamic_pointer_cast<ZeroRateConvention>(convention);
    DayCounter quoteDayCounter = zeroConvention->dayCounter();
    for (Size i = 0; i < zeroQuotes.size(); ++i) {
        QL_REQUIRE(quoteDayCounter == zeroQuotes[i]->dayCounter(),
                   "The day counter should be the same between the conventions"
                   "and the quote.");
        Date resolvedDate;
        if (!zeroQuotes[i]->tenorBased()) {
            resolvedDate = zeroQuotes[i]->date();
        } else {
            QL_REQUIRE(zeroConvention->tenorBased(), "Using tenor based "
                                                     "zero rates without tenor based zero rate conventions.");
            resolvedDate = asofDate_;
            if (zeroConvention->spotLag() > 0) {
                resolvedDate = zeroConvention->spotCalendar().advance(resolvedDate, zeroConvention->spotLag() * Days);
            }
            resolvedDate = zeroConvention->tenorCalendar().advance(resolvedDate, zeroQuotes[i]->tenor(),
                                                                   zeroConvention->rollConvention(), zeroConvention->eom());
        }
        data[resolvedDate] = zeroQuotes[i]->quote()->value();
        quoteLabel[resolvedDate] = zeroQuotes[i]->name();
    }

    QL_REQUIRE(data.size() > 0, "No market data found for curve spec "
                                    << curveSpec_[index]->name() << " with as of date " << io::iso_date(asofDate_));

    // \todo review - more flexible (flat vs. linear extrap)?
    if (data.begin()->first > asofDate_) {
        Rate rate = data.begin()->second;
        data[asofDate_] = rate;
        DLOG("Insert zero curve point at time zero for " << curveSpec_[index]->name() << ": "
                                                         << "date " << QuantLib::io::iso_date(asofDate_) << ", "
                                                         << "zero " << fixed << setprecision(4) << data[asofDate_]);
    }

    QL_REQUIRE(data.size() > 1, "The single zero rate quote provided "
                                "should be associated with a date greater than as of date.");

    // First build temporary curves
    vector<Date> dates;
    vector<Rate> zeroes, discounts;
    dates.push_back(data.begin()->first);
    zeroes.push_back(data.begin()->second);
    discounts.push_back(1.0);

    Compounding zeroCompounding = zeroConvention->compounding();
    Frequency zeroCompoundingFreq = zeroConvention->compoundingFrequency();
    map<Date, Rate>::iterator it;
    for (it = ++data.begin(); it != data.end(); ++it) {
        dates.push_back(it->first);
        InterestRate tempRate(it->second, quoteDayCounter, zeroCompounding, zeroCompoundingFreq);
        Time t = quoteDayCounter.yearFraction(asofDate_, it->first);
        /* Convert zero rate to continuously compounded if necessary */
        if (zeroCompounding == Continuous) {
            zeroes.push_back(it->second);
        } else {
            zeroes.push_back(tempRate.equivalentRate(Continuous, NoFrequency, t));
        }
        discounts.push_back(tempRate.discountFactor(t));
        TLOG("Add zero curve point for " << curveSpec_[index]->name() << ": " << io::iso_date(dates.back()) << " "
                                         << fixed << setprecision(4) << zeroes.back() << " / " << discounts.back());
    }

    QL_REQUIRE(dates.size() == zeroes.size(), "Date and zero vectors differ in size.");
    QL_REQUIRE(dates.size() == discounts.size(), "Date and discount vectors differ in size.");

    // Now build curve with requested conventions
    if (interpolationVariable_[index] == YieldCurve::InterpolationVariable::Zero) {
        QuantLib::ext::shared_ptr<YieldTermStructure> tempCurve =
            zerocurve(dates, zeroes, quoteDayCounter, interpolationMethod_[index], extrapolationMethod_[index],
                      excludeT0FromInterpolation_[index]);
        zeroes.clear();
        for (Size i = 0; i < dates.size(); ++i) {
            Rate zero = tempCurve->zeroRate(dates[i], zeroDayCounter_[index], Continuous);
            zeroes.push_back(zero);
        }
        p_[index] = zerocurve(dates, zeroes, zeroDayCounter_[index], interpolationMethod_[index],
                              extrapolationMethod_[index], excludeT0FromInterpolation_[index]);
    } else if (interpolationVariable_[index] == YieldCurve::InterpolationVariable::Discount) {
        QuantLib::ext::shared_ptr<YieldTermStructure> tempCurve =
            discountcurve(dates, discounts, quoteDayCounter, interpolationMethod_[index], extrapolationMethod_[index],
                          excludeT0FromInterpolation_[index]);
        discounts.clear();
        for (Size i = 0; i < dates.size(); ++i) {
            DiscountFactor discount = tempCurve->discount(dates[i]);
            discounts.push_back(discount);
        }
        p_[index] = discountcurve(dates, discounts, zeroDayCounter_[index], interpolationMethod_[index],
                                  extrapolationMethod_[index], excludeT0FromInterpolation_[index]);
    } else {
        QL_FAIL("Unknown yield curve interpolation variable.");
    }

    if (buildCalibrationInfo_) {
        for (auto const& [d, label] : quoteLabel) {
            RateHelperData rhd;
            rhd.mainPillarDate = d;
            rhd.mdQuoteLabel = label;
            rhd.mdQuoteValue = data.at(d);
            rhd.rateHelperType = "Direct Zero";
            rateHelperData_[index].push_back(rhd);
        }
    }
}

void YieldCurve::buildZeroSpreadedCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() <= 1, "More than one zero spreaded curve "
                                                  "segment not supported yet.");
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::ZeroSpread,
               "The curve segment is not of type Zero Spread.");

    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();

    QuantLib::ext::shared_ptr<ZeroSpreadedYieldCurveSegment> segment =
        QuantLib::ext::dynamic_pointer_cast<ZeroSpreadedYieldCurveSegment>(curveSegments_[index][0]);
    auto quoteIDs = segment->quotes();

    Date today = Settings::instance().evaluationDate();

    vector<string> quotesVector;
    quotesVector.reserve(quoteIDs.size());
    std::transform(quoteIDs.begin(), quoteIDs.end(), std::back_inserter(quotesVector),
                   [](const std::pair<string, bool>& pair) { return pair.first; });
    auto wildcard = getUniqueWildcard(quotesVector);
    std::set<QuantLib::ext::shared_ptr<MarketDatum>> marketData;
    if (wildcard) {
        marketData = loader_.get(*wildcard, asofDate_);
    } else {
        for (Size i = 0; i < quoteIDs.size(); ++i) {
            if (QuantLib::ext::shared_ptr<MarketDatum> md = loader_.get(quoteIDs[i], asofDate_))
                marketData.insert(md);
        }
    }

    vector<pair<Date, Handle<Quote>>> nodes;
    nodes.reserve(marketData.size());

    // process market data
    for (const auto& marketQuote : marketData) {
        QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::ZERO,
                   "Market quote not of type zero.");
        QL_REQUIRE(marketQuote->quoteType() == MarketDatum::QuoteType::YIELD_SPREAD,
                   "Market quote not of type yield spread.");
        QuantLib::ext::shared_ptr<ZeroQuote> zeroQuote = QuantLib::ext::dynamic_pointer_cast<ZeroQuote>(marketQuote);
        // If not using wildcard, verify quote is in config list
        if (!wildcard) {
            auto it = std::find_if(quoteIDs.begin(), quoteIDs.end(),
                                   [&](const std::pair<string, bool>& p) { return p.first == marketQuote->name(); });
            if (it == quoteIDs.end())
                continue;
        }
        nodes.emplace_back(zeroQuote->tenorBased() ? today + zeroQuote->tenor() : zeroQuote->date(),
                           zeroQuote->quote());
    }

    QL_REQUIRE(!nodes.empty(),
               "Cannot build curve with spec " << curveSpec_[index]->name() << " because there are no spread quotes");

    std::sort(nodes.begin(), nodes.end(), [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });

    vector<Date> dates;
    vector<Handle<Quote>> quoteHandles;
    dates.reserve(nodes.size());
    quoteHandles.reserve(nodes.size());
    for (auto& [date, quote] : nodes) {
        dates.emplace_back(date);
        quoteHandles.emplace_back(std::move(quote));
    }

    string referenceCurveID = segment->referenceCurveID();
    QuantLib::Handle<YieldTermStructure> referenceCurve;
    if (referenceCurveID != curveConfig_[index]->curveID() && !referenceCurveID.empty()) {
        referenceCurveID = yieldCurveKey(currency_[index], referenceCurveID);
        auto it = requiredYieldCurveHandles_.find(referenceCurveID);
        if (it != requiredYieldCurveHandles_.end()) {
            referenceCurve = it->second;
        } else {
            QL_FAIL("The reference curve, " << referenceCurveID
                                            << ", required in the building "
                                               "of the curve, "
                                            << curveSpec_[index]->name() << ", was not found.");
        }
    }

    QuantLib::ext::shared_ptr<Convention> convention = conventions->get(segment->conventionsID());
    QL_REQUIRE(convention, "No conventions found with ID: " << segment->conventionsID());
    QL_REQUIRE(convention->type() == Convention::Type::Zero, "Conventions ID does not give zero rate conventions.");
    QuantLib::ext::shared_ptr<ZeroRateConvention> zeroConvention =
        QuantLib::ext::dynamic_pointer_cast<ZeroRateConvention>(convention);
    Compounding comp = zeroConvention->compounding();
    Frequency freq = zeroConvention->compoundingFrequency();

    p_[index] = QuantLib::ext::shared_ptr<YieldTermStructure>(
        new PiecewiseZeroSpreadedTermStructure(referenceCurve, quoteHandles, dates, comp, freq));
}

void YieldCurve::buildWeightedAverageCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() == 1,
               "One segment required for weighted average curve, got " << curveSegments_[index].size());
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::WeightedAverage,
               "The curve segment is not of type Weighted Average.");
    auto segment = QuantLib::ext::dynamic_pointer_cast<WeightedAverageYieldCurveSegment>(curveSegments_[index][0]);
    QL_REQUIRE(segment != nullptr, "expected WeightedAverageYieldCurveSegment, this is unexpected");
    auto it1 =
        requiredYieldCurveHandles_.find(yieldCurveKey(currency_[index], segment->referenceCurveID1()));
    auto it2 =
        requiredYieldCurveHandles_.find(yieldCurveKey(currency_[index], segment->referenceCurveID2()));
    QL_REQUIRE(it1 != requiredYieldCurveHandles_.end(),
               "Could not find reference curve1: " << segment->referenceCurveID1());
    QL_REQUIRE(it2 != requiredYieldCurveHandles_.end(),
               "Could not find reference curve2: " << segment->referenceCurveID2());
    p_[index] = QuantLib::ext::make_shared<WeightedYieldTermStructure>(it1->second, it2->second, segment->weight1(),
                                                                       segment->weight2());
}

void YieldCurve::buildYieldPlusDefaultCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() == 1,
               "One segment required for yield plus default curve, got " << curveSegments_[index].size());
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::YieldPlusDefault,
               "The curve segment is not of type Yield Plus Default.");
    auto segment = QuantLib::ext::dynamic_pointer_cast<YieldPlusDefaultYieldCurveSegment>(curveSegments_[index][0]);
    QL_REQUIRE(segment != nullptr, "expected YieldPlusDefaultCurveSegment, this is unexpected");
    auto it = requiredYieldCurveHandles_.find(yieldCurveKey(currency_[index], segment->referenceCurveID()));
    QL_REQUIRE(it != requiredYieldCurveHandles_.end(),
               "Could not find reference curve: " << segment->referenceCurveID());
    std::vector<Handle<DefaultProbabilityTermStructure>> defaultCurves;
    std::vector<Handle<Quote>> recRates;
    for (Size i = 0; i < segment->defaultCurveIDs().size(); ++i) {
        auto it = requiredDefaultCurves_.find(segment->defaultCurveIDs()[i]);
        QL_REQUIRE(it != requiredDefaultCurves_.end(),
                   "Could not find default curve: " << segment->defaultCurveIDs()[i]);
        defaultCurves.push_back(Handle<DefaultProbabilityTermStructure>(it->second->creditCurve()->curve()));
        recRates.push_back(Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(it->second->recoveryRate())));
    }
    p_[index] = QuantLib::ext::make_shared<YieldPlusDefaultYieldTermStructure>(it->second, defaultCurves, recRates,
                                                                               segment->weights());
}

void YieldCurve::buildIborFallbackCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() == 1,
               "One segment required for ibor fallback curve, got " << curveSegments_[index].size());
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::IborFallback,
               "The curve segment is not of type Ibor Fallback");
    auto segment = QuantLib::ext::dynamic_pointer_cast<IborFallbackCurveSegment>(curveSegments_[index][0]);
    QL_REQUIRE(segment != nullptr, "expected IborFallbackCurve, internal error");
    auto it = requiredYieldCurveHandles_.find(segment->rfrCurve());
    QL_REQUIRE(it != requiredYieldCurveHandles_.end(), "Could not find rfr curve: '" << segment->rfrCurve() << "')");
    QL_REQUIRE(
        (segment->rfrIndex() && segment->spread()) || iborFallbackConfig_->isIndexReplaced(segment->iborIndex()),
        "buildIborFallbackCurve(): ibor index '"
            << segment->iborIndex()
            << "' must be specified in ibor fallback config, if RfrIndex or Spread is not specified in curve config");
    std::string rfrIndexName =
        segment->rfrIndex() ? *segment->rfrIndex() : iborFallbackConfig_->fallbackData(segment->iborIndex()).rfrIndex;
    Real spread =
        segment->spread() ? *segment->spread() : iborFallbackConfig_->fallbackData(segment->iborIndex()).spread;
    // we don't support convention based indices here, this might change with ore ticket 1758
    Handle<YieldTermStructure> dummyCurve(
        QuantLib::ext::make_shared<FlatForward>(asofDate_, 0.0, zeroDayCounter_[index]));
    auto originalIndex = parseIborIndex(segment->iborIndex(), dummyCurve);
    auto rfrIndex = QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(parseIborIndex(rfrIndexName, it->second));
    QL_REQUIRE(rfrIndex, "buidlIborFallbackCurve(): rfr index '"
                             << rfrIndexName << "' could not be cast to OvernightIndex, is this index name correct?");
    DLOG("building ibor fallback curve for '" << segment->iborIndex() << "' with rfrIndex='" << rfrIndexName
                                              << "' and spread=" << spread);
    if (auto on = QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(originalIndex)) {
        p_[index] = QuantLib::ext::make_shared<IborFallbackCurve>(on, rfrIndex, spread, Date::minDate());
    } else {
        p_[index] = QuantLib::ext::make_shared<IborFallbackCurve>(originalIndex, rfrIndex, spread, Date::minDate());
    }
}

void YieldCurve::buildDiscountCurve(const std::size_t index) {

    QL_REQUIRE(curveSegments_[index].size() <= 1, "More than one discount curve "
                                                  "segment not supported yet.");
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::Discount,
               "The curve segment is not of type Discount.");

    // Create the (date, discount) pairs.
    map<Date, DiscountFactor> data;
    QuantLib::ext::shared_ptr<DirectYieldCurveSegment> discountCurveSegment =
        QuantLib::ext::dynamic_pointer_cast<DirectYieldCurveSegment>(curveSegments_[index][0]);
    auto discountQuoteIDs = discountCurveSegment->quotes();

    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();

    vector<string> quotes;
    quotes.reserve(discountQuoteIDs.size()); // Reserve space for efficiency

    std::transform(discountQuoteIDs.begin(), discountQuoteIDs.end(), std::back_inserter(quotes),
                   [](const std::pair<string, bool>& pair) {
                       return pair.first; // Extract only the quote part
                   });

    auto wildcard = getUniqueWildcard(quotes);
    std::set<QuantLib::ext::shared_ptr<MarketDatum>> marketData;
    if (wildcard) {
        marketData = loader_.get(*wildcard, asofDate_);
    } else {
        for (Size i = 0; i < discountQuoteIDs.size(); ++i) {
            ext::shared_ptr<MarketDatum> marketQuote = loader_.get(discountQuoteIDs[i], asofDate_);
            if (marketQuote)
                marketData.insert(marketQuote);
        }
    }

    map<Date, string> quoteLabel;  // resolved date -> quote name, used to populate calibration info
    int multipleQuotes = 0;
    for (const auto& marketQuote : marketData) {
        QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::DISCOUNT,
                   "Market quote not of type Discount.");
        QuantLib::ext::shared_ptr<DiscountQuote> discountQuote =
            QuantLib::ext::dynamic_pointer_cast<DiscountQuote>(marketQuote);
        // If not using wildcard, verify quote is in config list
        if (!wildcard) {
            auto it = std::find_if(discountQuoteIDs.begin(), discountQuoteIDs.end(),
                                   [&](const std::pair<string, bool>& p) { return p.first == marketQuote->name(); });
            if (it == discountQuoteIDs.end())
                continue;
        }
        if (discountQuote->date() != Date()) {

            data[discountQuote->date()] = discountQuote->quote()->value();
            quoteLabel[discountQuote->date()] = discountQuote->name();

        } else if (discountQuote->tenor() != Period()) {

            QuantLib::ext::shared_ptr<Convention> convention = conventions->get(discountCurveSegment->conventionsID());
            QuantLib::ext::shared_ptr<ZeroRateConvention> zeroConvention =
                QuantLib::ext::dynamic_pointer_cast<ZeroRateConvention>(convention);
            QL_REQUIRE(zeroConvention, "could not cast to ZeroRateConvention");

            Calendar cal = zeroConvention->tenorCalendar();
            BusinessDayConvention rollConvention = zeroConvention->rollConvention();
            Date date = cal.adjust(cal.adjust(asofDate_, rollConvention) + discountQuote->tenor(), rollConvention);
            DLOG("YieldCurve::buildDiscountCurve - tenor " << discountQuote->tenor() << " to date "
                                                           << io::iso_date(date));

            // check if date already included
            if (data.find(date) != data.end())
                multipleQuotes++;

            data[date] = discountQuote->quote()->value();
            quoteLabel[date] = discountQuote->name();

        } else {
            QL_FAIL("YieldCurve::buildDiscountCurve - neither date nor tenor recognised");
        }
    }

    // Some logging and checks
    QL_REQUIRE(data.size() > 0, "No market data found for curve spec "
                                    << curveSpec_[index]->name() << " with as of date " << io::iso_date(asofDate_));
    if (!wildcard) {
        QL_REQUIRE(data.size() == quotes.size() - multipleQuotes,
                   "Found " << data.size() + multipleQuotes << " quotes, but " << quotes.size()
                            << " quotes given in config " << curveConfig_[index]->curveID());
    }

    if (data.begin()->first > asofDate_) {
        DLOG("Insert discount curve point at time zero for " << curveSpec_[index]->name());
        data[asofDate_] = 1.0;
    }

    QL_REQUIRE(data.size() > 1, "The single discount quote provided "
                                "should be associated with a date greater than as of date.");

    // First build a temporary discount curve
    vector<Date> dates;
    vector<DiscountFactor> discounts;
    map<Date, DiscountFactor>::iterator it;
    for (it = data.begin(); it != data.end(); ++it) {
        dates.push_back(it->first);
        discounts.push_back(it->second);
        DLOG("Add discount curve point for " << curveSpec_[index]->name() << ": " << io::iso_date(dates.back()) << " "
                                             << discounts.back());
    }

    QL_REQUIRE(dates.size() == discounts.size(), "Date and discount vectors differ in size.");

    QuantLib::ext::shared_ptr<YieldTermStructure> tempDiscCurve =
        discountcurve(dates, discounts, zeroDayCounter_[index], interpolationMethod_[index],
                      extrapolationMethod_[index], excludeT0FromInterpolation_[index]);

    // Now build curve with requested conventions
    if (interpolationVariable_[index] == YieldCurve::InterpolationVariable::Discount) {
        p_[index] = tempDiscCurve;
    } else if (interpolationVariable_[index] == YieldCurve::InterpolationVariable::Zero) {
        vector<Rate> zeroes;
        for (Size i = 0; i < dates.size(); ++i) {
            Rate zero = tempDiscCurve->zeroRate(dates[i], zeroDayCounter_[index], Continuous);
            zeroes.push_back(zero);
        }
        p_[index] = zerocurve(dates, zeroes, zeroDayCounter_[index], interpolationMethod_[index],
                              extrapolationMethod_[index], excludeT0FromInterpolation_[index]);
    } else {
        QL_FAIL("Unknown yield curve interpolation variable.");
    }

    if (buildCalibrationInfo_) {
        for (auto const& [d, label] : quoteLabel) {
            RateHelperData rhd;
            rhd.mainPillarDate = d;
            rhd.mdQuoteLabel = label;
            rhd.mdQuoteValue = data.at(d);
            rhd.rateHelperType = "Direct Discount";
            rateHelperData_[index].push_back(rhd);
        }
    }
}

void YieldCurve::buildBootstrappedCurve() {

    std::vector<QuantLib::ext::shared_ptr<YieldTermStructure>> yieldTermStructures;
    std::vector<std::vector<QuantLib::Date>> curvePillarDates;
    std::vector<std::string> curveSpecNames;
    std::vector<std::vector<RateHelperData>> instrumentSets;
    std::vector<Size> mixedInterpolationSizes;

    Real maxAccuracy = 0.0;

    vector<RateHelperData> instruments;

    for (Size index : bootstrappedCurveIndices_) {

        DLOG("Building " << curveSpec_[index]->name());

        QL_REQUIRE(!curveSegments_[index].empty(), "no curve segments defined.");

        /* Loop over segments and add helpers for each segment. */

        DLOG("Building instrument sets for yield curve segments 0..." << curveSegments_[index].size() - 1);

        std::vector<std::vector<RateHelperData>> instrumentsPerSegment(curveSegments_[index].size());

        for (Size i = 0; i < curveSegments_[index].size(); ++i) {

            DLOG("Processing segment #" << i << ", type " << curveSegments_[index][i]->type() << ", conventions "
                                        << curveSegments_[index][i]->conventionsID() << ", pillarChoice "
                                        << curveSegments_[index][i]->pillarChoice() << ", duplicatePillarPolicy "
                                        << curveSegments_[index][i]->duplicatePillarPolicy() << ", priority "
                                        << curveSegments_[index][i]->priority() << ", minDistance "
                                        << curveSegments_[index][i]->minDistance());

            switch (curveSegments_[index][i]->type()) {
            case YieldCurveSegment::Type::Deposit:
                addDeposits(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::FRA:
                addFras(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::Future:
                addFutures(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::OIS:
                addOISs(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::Swap:
                addSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::AverageOIS:
                addAverageOISs(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::TenorBasis:
                addTenorBasisSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::TenorBasisTwo:
                addTenorBasisTwoSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::BMABasis:
                addBMABasisSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::FXForward:
                addFXForwards(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::CrossCcyBasis:
                addCrossCcyBasisSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            case YieldCurveSegment::Type::CrossCcyFixFloat:
                addCrossCcyFixFloatSwaps(index, curveSegments_[index][i], instrumentsPerSegment[i]);
                break;
            default:
                QL_FAIL("Yield curve segment type not recognized.");
                break;
            }
        }

        /* Handle instruments with duplicate (main) pillar dates */

        for (Size i = 0; i < curveSegments_[index].size(); ++i) {
            std::stable_sort(instrumentsPerSegment[i].begin(), instrumentsPerSegment[i].end(),
                             [](const RateHelperData& x, const RateHelperData& y) {
                                 return x.mainPillarDate < y.mainPillarDate;
                             });

            for (auto it = instrumentsPerSegment[i].begin(); it != instrumentsPerSegment[i].end();) {
                if (std::next(it, 1) != instrumentsPerSegment[i].end() && (*it).mainPillarDate != Date() &&
                    it->mainPillarDate == std::next(it, 1)->mainPillarDate) {
                    DLOG("Found instruments with identical pillar date "
                         << it->mainPillarDate << " in segment #" << i << ", apply policy "
                         << curveSegments_[index][i]->duplicatePillarPolicy());
                    switch (curveSegments_[index][i]->duplicatePillarPolicy()) {
                    case YieldCurveSegment::DuplicatePillarPolicy::KeepLast:
                        it = instrumentsPerSegment[i].erase(it);
                        break;
                    case YieldCurveSegment::DuplicatePillarPolicy::KeepFirst:
                        instrumentsPerSegment[i].erase(std::next(it, 1));
                        break;
                    case YieldCurveSegment::DuplicatePillarPolicy::KeepDated: {
                        auto next = std::next(it, 1);
                        bool keepFirst = it->datedQuote && !next->datedQuote;
                        const string retainedQuote = keepFirst ? it->mdQuoteLabel : next->mdQuoteLabel;
                        const string discardedQuote = keepFirst ? next->mdQuoteLabel : it->mdQuoteLabel;
                        DLOG("KeepDated retained quote '" << retainedQuote << "' and discarded quote '"
                                                         << discardedQuote << "'");
                        if (keepFirst)
                            instrumentsPerSegment[i].erase(next);
                        else
                            it = instrumentsPerSegment[i].erase(it);
                        break;
                    }
                    case YieldCurveSegment::DuplicatePillarPolicy::KeepAll:
                        ++it;
                        break;
                    case YieldCurveSegment::DuplicatePillarPolicy::ThrowError:
                        QL_FAIL("Found instruments with identical pillar date "
                                << it->mainPillarDate << " in segment #" << i << ". Abort, since policy is "
                                << curveSegments_[index][i]->duplicatePillarPolicy());
                    default:
                        QL_FAIL("unhandled duplicate pillar policy "
                                << curveSegments_[index][i]->duplicatePillarPolicy());
                    }
                } else
                    ++it;
            }
        }

        /* Determine min and max pillar date in each segment */

        std::vector<std::pair<Date, Date>> minMaxDatePerSegment(curveSegments_[index].size());
        for (Size i = 0; i < curveSegments_[index].size(); ++i) {
            Date minDate = Date::maxDate();
            Date maxDate = Date::minDate();
            for (auto const& r : instrumentsPerSegment[i]) {
                minDate = std::min(minDate, r.minPillarDate());
                maxDate = std::max(maxDate, r.maxPillarDate());
            }
            minMaxDatePerSegment[i] = std::make_pair(minDate, maxDate);
            DLOG("curve segment #" << i << " has min pillar date " << minMaxDatePerSegment[i].first
                                   << ", max pillar date " << minMaxDatePerSegment[i].second);
        }

        /* If there are two segments with different priorities and overlapping instruments, remove instruments as
         * appropriate */

        DLOG("checking overlap of segments and remove instruments");

        for (Size i = 0; i < curveSegments_[index].size(); ++i) {
            Size initialSize = instrumentsPerSegment[i].size();

            if (i < curveSegments_[index].size() - 1 &&
                curveSegments_[index][i]->priority() > curveSegments_[index][i + 1]->priority()) {
                DLOG("checking overlap between segment #"
                     << i << " with priority " << curveSegments_[index][i]->priority() << " and segment #" << (i + 1)
                     << " with priority " << curveSegments_[index][i + 1]->priority());
                for (auto it = instrumentsPerSegment[i].begin(); it != instrumentsPerSegment[i].end();) {
                    if (it->maxPillarDate() >
                        minMaxDatePerSegment[i + 1].first - curveSegments_[index][i]->minDistance()) {
                        DLOG("Removing instrument in segment #"
                             << i << " (priority " << curveSegments_[index][i]->priority()
                             << ") because its (max) pillar date " << it->maxPillarDate() << " > "
                             << minMaxDatePerSegment[i + 1].first << " (min pillar date in segment #" << (i + 1)
                             << ", priority " << curveSegments_[index][i + 1]->priority() << ") minus "
                             << curveSegments_[index][i]->minDistance() << " (min distance in segment #" << i << ")");
                        it = instrumentsPerSegment[i].erase(it);
                    } else
                        ++it;
                }
            }
            if (i > 0 && curveSegments_[index][i - 1]->priority() < curveSegments_[index][i]->priority()) {
                DLOG("checking overlap between segment #"
                     << i - 1 << " with priority " << curveSegments_[index][i - 1]->priority() << " and segment #" << i
                     << " with priority " << curveSegments_[index][i]->priority());
                for (auto it = instrumentsPerSegment[i].begin(); it != instrumentsPerSegment[i].end();) {
                    if (it->minPillarDate() <
                        minMaxDatePerSegment[i - 1].second + curveSegments_[index][i - 1]->minDistance()) {
                        DLOG("Removing instrument in segment #"
                             << i << " (priority " << curveSegments_[index][i]->priority()
                             << ") because its (min) pillar date " << it->minPillarDate() << " < "
                             << minMaxDatePerSegment[i - 1].second << " (max pillar date in segment #" << (i - 1)
                             << ", priority " << curveSegments_[index][i - 1]->priority() << ") plus "
                             << curveSegments_[index][i - 1]->minDistance() << " (min distance in segment #" << (i - 1)
                             << ")");
                        it = instrumentsPerSegment[i].erase(it);
                    } else
                        ++it;
                }
            }

            // Check if whole segment has been removed
            if (initialSize > 0 && instrumentsPerSegment[i].empty()) {
                std::map<std::string, std::string> subFields;
                subFields["curveId"] = curveSpec_[index]->name();
                subFields["segmentType"] = ore::data::to_string(curveSegments_[index][i]->type());
                subFields["segmentNumber"] = std::to_string(i);
                StructuredMessage(StructuredMessage::Category::Warning, StructuredMessage::Group::Configuration,
                                  "Entire yield curve segment has been removed", subFields)
                    .log();
            }
        }

        /* Set mixed interpolation size using the specified cutoff for the number of segments */

        QL_REQUIRE(curveConfig_[index]->mixedInterpolationCutoff() <= curveSegments_[index].size(),
                   "mixed interpolation cutoff (" << curveConfig_[index]->mixedInterpolationCutoff()
                                                  << ") can not be greater than the number of curve segments ("
                                                  << curveSegments_[index].size() << ")");
        std::set<Date> tmpPillarDates;
        for (Size i = 0; i < curveConfig_[index]->mixedInterpolationCutoff(); ++i) {
            std::for_each(instrumentsPerSegment[i].begin(), instrumentsPerSegment[i].end(),
                          [&tmpPillarDates](const RateHelperData& r) {
                              if (r.mainPillarDate != Date())
                                  tmpPillarDates.insert(r.mainPillarDate);
                              tmpPillarDates.insert(r.addPillarDates.begin(), r.addPillarDates.end());
                          });
        }
        Size mixedInterpolationSize = tmpPillarDates.size();
        DLOG("mixed interpolation size is " << mixedInterpolationSize);

        /* Now put all remaining instruments into a single vector. */

        vector<RateHelperData> instruments;
        for (Size i = 0; i < curveSegments_[index].size(); ++i) {
            instruments.insert(instruments.end(), instrumentsPerSegment[i].begin(), instrumentsPerSegment[i].end());
            DLOG("Adding " << instrumentsPerSegment[i].size() << " instruments for segment #" << i);
        }

        /* Build the bootstrapped curve from the instruments. */

        DLOG("Bootstrapping with " << instruments.size() << " instruments");
        QL_REQUIRE(instruments.size() > 0,
                   "Empty instrument list for date = " << io::iso_date(asofDate_)
                                                       << " and curve = " << curveSpec_[index]->name());

        auto [yts, pillarDates] = buildPiecewiseCurve(index, mixedInterpolationSize, instruments);
        curvePillarDates.push_back(pillarDates);
        yieldTermStructures.push_back(yts);
        curveSpecNames.push_back(curveSpec_[index]->name());
        instrumentSets.push_back(instruments);
        mixedInterpolationSizes.push_back(mixedInterpolationSize);

        maxAccuracy = std::max(maxAccuracy, curveConfig_[index]->bootstrapConfig().accuracy());

    } // loop set of indices for multi-curve bootstrapping

    // if we have more than one curve to build, set up the multicurve bootstrapper

    if (yieldTermStructures.size() > 1) {
        multiCurve_ = ext::make_shared<MultiCurve>(maxAccuracy);
        for (Size i = 0; i < yieldTermStructures.size(); ++i) {
            yieldTermStructures[i] = *multiCurve_->addBootstrappedCurve(requiredYieldCurveHandles_[curveSpecNames[i]],
                                                                        std::move(yieldTermStructures[i]));
        }
    } else {
        /* we link the handle to the yts to keep the yts alive for the scope of this YieldCurve instance, because we
           might need it to generate rate helper cashflows (calibration info) despite it was flatttened below */
        requiredYieldCurveHandles_[curveSpecNames[0]].linkTo(yieldTermStructures[0]);
    }

    // flatten the piecewise curves

    Size i = 0;
    for (Size index : bootstrappedCurveIndices_) {

        // Need the flattened yield term structure in both branches below.
        auto flattenedYts = flattenPiecewiseCurve(index, yieldTermStructures[i], mixedInterpolationSizes[i],
            instrumentSets[i], curvePillarDates[i]);

        if (preserveQuoteLinkage_) {
            p_[index] = yieldTermStructures[i];
            if (!extrapolation_[index])
                p_[index]->enableExtrapolation(false);
            flattenedYtshs_.emplace(index, flattenedYts);
        } else {
            p_[index] = flattenedYts;
        }

        populateNodeInfo(index, instrumentSets[i]);
        ++i;
    }
}

void YieldCurve::buildDiscountRatioCurve(const std::size_t index, const CurveConfigurations& curveConfigs) {
    QL_REQUIRE(curveSegments_[index].size() == 1, "A discount ratio curve must contain exactly one segment");
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::DiscountRatio,
               "The curve segment is not of type 'DiscountRatio'.");

    QuantLib::ext::shared_ptr<DiscountRatioYieldCurveSegment> segment =
        QuantLib::ext::dynamic_pointer_cast<DiscountRatioYieldCurveSegment>(curveSegments_[index][0]);

    // Find the underlying curves in the reference curves
    if (curveConfigs.hasYieldCurveConfig(segment->baseCurveId())) {
        std::string baseCurveIdCcy = curveConfigs.yieldCurveConfig(segment->baseCurveId())->currency();
        QL_REQUIRE(segment->baseCurveCurrency() == baseCurveIdCcy,
                   "discountingIndex " << segment->baseCurveId() << " is inconsistent with baseCurrency "
                                       << segment->baseCurveCurrency());
    }

    auto baseCurve = getYieldCurve(index, segment->baseCurveCurrency(), segment->baseCurveId());
    auto numCurve = getYieldCurve(index, segment->numeratorCurveCurrency(), segment->numeratorCurveId());
    auto denCurve = getYieldCurve(index, segment->denominatorCurveCurrency(), segment->denominatorCurveId());
    p_[index] = QuantLib::ext::make_shared<DiscountRatioModifiedCurve>(baseCurve, numCurve, denCurve);
}

QuantLib::Handle<YieldTermStructure> YieldCurve::getYieldCurve(const std::size_t index, const string& ccy,
                                                               const string& id) const {
    if (id != curveConfig_[index]->curveID() && !id.empty()) {
        string idLookup = yieldCurveKey(parseCurrency(ccy), id);
        auto it = requiredYieldCurveHandles_.find(idLookup);
        QL_REQUIRE(it != requiredYieldCurveHandles_.end(),
                   "The curve '" << idLookup << "' required in the building of the curve '" << curveSpec_[index]->name()
                                 << "' was not found.");
        return it->second;
    } else {
        return Handle<YieldTermStructure>();
    }
}

void YieldCurve::buildFittedBondCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() == 1, "FittedBond curve must contain exactly one segment.");
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::FittedBond,
               "The curve segment is not of type 'FittedBond'.");

    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();

    QuantLib::ext::shared_ptr<FittedBondYieldCurveSegment> curveSegment =
        QuantLib::ext::dynamic_pointer_cast<FittedBondYieldCurveSegment>(curveSegments_[index][0]);
    QL_REQUIRE(curveSegment != nullptr, "could not cast to FittedBondYieldCurveSegment, this is unexpected");

    // init calibration info for this curve

    auto calInfo = QuantLib::ext::make_shared<FittedBondCurveCalibrationInfo>();
    if (buildCalibrationInfo_) {
        calInfo->dayCounter = zeroDayCounter_[index].name();
        calInfo->currency = currency_[index].code();
    }

    // build vector of bond helpers

    auto quoteIDs = curveSegment->quotes();
    std::vector<QuantLib::ext::shared_ptr<QuantLib::Bond>> bonds;
    std::vector<QuantLib::ext::shared_ptr<BondHelper>> helpers;
    std::vector<Real> marketPrices, marketYields;
    std::vector<std::string> securityIDs;
    std::vector<Date> securityMaturityDates;
    Date lastMaturity = Date::minDate(), firstMaturity = Date::maxDate();

    // not really relevant, we just need a working engine configuration so that the bond can be built
    // the pricing engine here is _not_ used during the curve fitting, for this a local engine is
    // set up within FittedBondDiscountCurve
    auto engineData = QuantLib::ext::make_shared<EngineData>();
    engineData->setModel("Bond", "DiscountedCashflows");
    engineData->setEngine("Bond", "DiscountingRiskyBondEngine");
    engineData->setEngineParameters("Bond", {{"TimestepPeriod", "6M"}});

    std::map<std::string, Handle<YieldTermStructure>> iborCurveMapping;
    for (auto const& c : curveSegment->indexCurves()) {
        auto index = parseIborIndex(c.first);
        auto key = yieldCurveKey(index->currency(), c.second);
        auto y = requiredYieldCurveHandles_.find(key);
        QL_REQUIRE(y != requiredYieldCurveHandles_.end(), "required yield curve '"
                                                              << key << "' for iborIndex '" << c.first
                                                              << "' not provided for fitted bond curve");
        iborCurveMapping[c.first] = y->second;
    }

    std::map<std::string, Handle<ZeroInflationIndex>> inflationIndexMapping;
    for (auto const& c : curveSegment->inflationIndexCurves()) {
        auto key = inflationCurveKey(c.first, c.second);
        auto y = requiredInflationCurveHandles_.find(key);
        QL_REQUIRE(y != requiredInflationCurveHandles_.end(), "required inflation curve '"
                                                                  << key << "' for inflationIndex '" << c.first
                                                                  << "' not provided for fitted bond curve");
        inflationIndexMapping[c.first] = y->second;
    }

    auto engineFactory = QuantLib::ext::make_shared<EngineFactory>(
        engineData, QuantLib::ext::make_shared<FittedBondCurveHelperMarket>(iborCurveMapping, inflationIndexMapping),
        std::map<MarketContext, string>(), referenceData_, iborFallbackConfig_);

    for (Size i = 0; i < quoteIDs.size(); ++i) {
        QuantLib::ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteIDs[i], asofDate_);
        if (marketQuote) {
            QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::BOND &&
                           marketQuote->quoteType() == MarketDatum::QuoteType::PRICE,
                       "Market quote not of type Bond / Price.");
            QuantLib::ext::shared_ptr<BondPriceQuote> bondQuote =
                QuantLib::ext::dynamic_pointer_cast<BondPriceQuote>(marketQuote);
            QL_REQUIRE(bondQuote, "market quote has type bond quote, but can not be casted, this is unexpected.");
            auto m = [](Real x) { return 100.0 * x; };
            Handle<Quote> rescaledBondQuote(
                QuantLib::ext::make_shared<DerivedQuote<decltype(m)>>(bondQuote->quote(), m));
            string securityID = bondQuote->securityID();

            QL_REQUIRE(referenceData_ != nullptr, "reference data required to build fitted bond curve");
            auto res = BondFactory::instance().build(engineFactory, referenceData_, securityID);
            auto qlInstr = res.bond;
            // skip bonds with settlement date <= curve reference date or which are otherwise non-tradeable
            if (qlInstr->settlementDate() > asofDate_ && QuantLib::BondFunctions::isTradable(*qlInstr)) {
                bonds.push_back(qlInstr);
                helpers.push_back(QuantLib::ext::make_shared<BondHelper>(rescaledBondQuote, qlInstr));
                Date thisMaturity = qlInstr->maturityDate();
                lastMaturity = std::max(lastMaturity, thisMaturity);
                firstMaturity = std::min(firstMaturity, thisMaturity);
                Real inflationFactor = res.inflationFactor();
                Real marketYield =
                    qlInstr->yield({rescaledBondQuote->value() * inflationFactor, QuantLib::Bond::Price::Clean},
                                   ActualActual(ActualActual::ISDA), Continuous, NoFrequency);
                DLOG("added bond " << securityID << ", maturity = " << QuantLib::io::iso_date(thisMaturity)
                                   << ", clean price = " << rescaledBondQuote->value() * inflationFactor
                                   << ", yield (cont,act/act) = " << marketYield);
                marketPrices.push_back(bondQuote->quote()->value() * inflationFactor);
                securityIDs.push_back(securityID);
                marketYields.push_back(marketYield);
                securityMaturityDates.push_back(thisMaturity);
            } else {
                DLOG("skipped bond " << securityID << " with settlement date "
                                     << QuantLib::io::iso_date(qlInstr->settlementDate()) << ", isTradable = "
                                     << std::boolalpha << QuantLib::BondFunctions::isTradable(*qlInstr));
            }
        }
    }

    calInfo->securities = securityIDs;
    calInfo->securityMaturityDates = securityMaturityDates;
    calInfo->marketPrices = marketPrices;
    calInfo->marketYields = marketYields;

    // fit bond curve to helpers

    QL_REQUIRE(helpers.size() >= 1, "no bonds for fitting bond curve");
    DLOG("Fitting bond curve with " << helpers.size() << " bonds.");

    Real minCutoffTime = 0.0, maxCutoffTime = QL_MAX_REAL;
    if (curveSegment->extrapolateFlat()) {
        minCutoffTime = zeroDayCounter_[index].yearFraction(asofDate_, firstMaturity);
        maxCutoffTime = zeroDayCounter_[index].yearFraction(asofDate_, lastMaturity);
        DLOG("extrapolate flat outside " << minCutoffTime << "," << maxCutoffTime);
    }

    QuantLib::ext::shared_ptr<FittedBondDiscountCurve::FittingMethod> method;
    switch (interpolationMethod_[index]) {
    case InterpolationMethod::ExponentialSplines:
        method = QuantLib::ext::make_shared<ExponentialSplinesFitting>(
            true, Array(), ext::shared_ptr<OptimizationMethod>(), Array(), minCutoffTime, maxCutoffTime);
        calInfo->fittingMethod = "ExponentialSplines";
        break;
    case InterpolationMethod::NelsonSiegel:
        method = QuantLib::ext::make_shared<NelsonSiegelFitting>(Array(), ext::shared_ptr<OptimizationMethod>(),
                                                                 Array(), minCutoffTime, maxCutoffTime);
        calInfo->fittingMethod = "NelsonSiegel";
        break;
    case InterpolationMethod::Svensson:
        method = QuantLib::ext::make_shared<SvenssonFitting>(Array(), ext::shared_ptr<OptimizationMethod>(), Array(),
                                                             minCutoffTime, maxCutoffTime);
        calInfo->fittingMethod = "Svensson";
        break;
    default:
        QL_FAIL("unknown fitting method");
    }

    QuantLib::ext::shared_ptr<FittedBondDiscountCurve> tmp, current;
    Real minError = QL_MAX_REAL;
    HaltonRsg halton(method->size(), 42);
    // TODO randomised optimisation seeds are only implemented for NelsonSiegel so far
    Size trials = 1;
    if (interpolationMethod_[index] == InterpolationMethod::NelsonSiegel) {
        trials = curveConfig_[index]->bootstrapConfig().maxAttempts();
    } else {
        if (curveConfig_[index]->bootstrapConfig().maxAttempts() > 1) {
            WLOG("randomised optimisation seeds not implemented for given interpolation method");
        }
    }
    for (Size i = 0; i < trials; ++i) {
        Array guess;
        // first guess is the default guess (empty array, will be set to a zero vector in
        // FittedBondDiscountCurve::calculate())
        if (i == 0) {
            if (interpolationMethod_[index] == InterpolationMethod::NelsonSiegel) {
                // first guess will be based on the last bond yield and first bond yield
                guess = Array(4);
                Integer maxMaturity = static_cast<Integer>(
                    std::distance(securityMaturityDates.begin(),
                                  std::max_element(securityMaturityDates.begin(), securityMaturityDates.end())));
                Integer minMaturity = static_cast<Integer>(
                    std::distance(securityMaturityDates.begin(),
                                  std::min_element(securityMaturityDates.begin(), securityMaturityDates.end())));
                guess[0] = marketYields[maxMaturity];            // long term yield
                guess[1] = marketYields[minMaturity] - guess[0]; // short term component
                guess[2] = 0.0;
                guess[3] = 5.0;
                DLOG("using smart NelsonSiegel guess for trial #" << (i + 1) << ": " << guess);
            }
        } else {
            auto seq = halton.nextSequence();
            guess = Array(seq.value.begin(), seq.value.end());
            if (interpolationMethod_[index] == InterpolationMethod::NelsonSiegel) {
                guess[0] = guess[0] * 0.10 - 0.05; // long term yield
                guess[1] = guess[1] * 0.10 - 0.05; // short term component
                guess[2] = guess[2] * 0.10 - 0.05; // medium term component
                guess[3] = guess[3] * 5.0;         // decay factor
                DLOG("using random NelsonSiegel guess for trial #" << (i + 1) << ": " << guess);
            } else {
                QL_FAIL("randomised optimisation seed not implemented");
            }
        }
        current = QuantLib::ext::make_shared<FittedBondDiscountCurve>(asofDate_, helpers, zeroDayCounter_[index],
                                                                      *method, 1.0e-10, 10000, guess);
        Real cost = std::sqrt(current->fitResults().minimumCostValue());
        if (cost < minError) {
            minError = cost;
            tmp = current;
        }
        DLOG("calibration trial #" << (i + 1) << " out of " << trials << ": cost = " << cost
                                   << ", best so far = " << minError);
        if (cost < curveConfig_[index]->bootstrapConfig().accuracy()) {
            DLOG("reached desired accuracy (" << curveConfig_[index]->bootstrapConfig().accuracy()
                                              << ") - do not attempt more calibrations");
            break;
        }
    }
    QL_REQUIRE(tmp, "no best solution found for fitted bond curve - this is unexpected.");

    if (Norm2(tmp->fitResults().solution()) < 1.0e-4) {
        WLOG("Fit solution is close to 0. The curve fitting should be reviewed.");
    }

    DLOG("Fitted Bond Curve Summary:");
    DLOG("   solution:   " << tmp->fitResults().solution());
    DLOG("   iterations: " << tmp->fitResults().numberOfIterations());
    DLOG("   cost value: " << minError);

    std::vector<Real> modelPrices, modelYields;
    auto engine = QuantLib::ext::make_shared<DiscountingBondEngine>(Handle<YieldTermStructure>(tmp));
    for (Size i = 0; i < bonds.size(); ++i) {
        bonds[i]->setPricingEngine(engine);
        modelPrices.push_back(bonds[i]->cleanPrice() / 100.0);
        modelYields.push_back(bonds[i]->yield({bonds[i]->cleanPrice(), QuantLib::Bond::Price::Clean},
                                              ActualActual(ActualActual::ISDA), Continuous, NoFrequency));
        DLOG("bond " << securityIDs[i] << ", model clean price = " << modelPrices.back()
                     << ", yield (cont,actact) = " << modelYields.back() << ", NPV = " << bonds[i]->NPV());
    }

    Real tolerance = curveConfig_[index]->bootstrapConfig().globalAccuracy() == Null<Real>()
                         ? curveConfig_[index]->bootstrapConfig().accuracy()
                         : curveConfig_[index]->bootstrapConfig().globalAccuracy();
    QL_REQUIRE(curveConfig_[index]->bootstrapConfig().dontThrow() || minError < tolerance,
               "Fitted Bond Curve cost value (" << minError << ") exceeds tolerance (" << tolerance << ")");

    if (extrapolation_[index])
        tmp->enableExtrapolation();

    p_[index] = tmp;

    Array solution = tmp->fitResults().solution();

    if (buildCalibrationInfo_) {
        calInfo->modelPrices = modelPrices;
        calInfo->modelYields = modelYields;
        calInfo->tolerance = tolerance;
        calInfo->costValue = minError;
        calInfo->solution = std::vector<double>(solution.begin(), solution.end());
        calInfo->iterations = static_cast<int>(tmp->fitResults().numberOfIterations());
        calibrationInfo_[index] = calInfo;
    }
}

void YieldCurve::buildBondYieldShiftedCurve(const std::size_t index) {
    QL_REQUIRE(curveSegments_[index].size() == 1,
               "One segment required for bond yield shifted curve, got " << curveSegments_[index].size());
    QL_REQUIRE(curveSegments_[index][0]->type() == YieldCurveSegment::Type::BondYieldShifted,
               "The curve segment is not of type Bond Yield Shifted.");
    auto segment = QuantLib::ext::dynamic_pointer_cast<BondYieldShiftedYieldCurveSegment>(curveSegments_[index][0]);
    QL_REQUIRE(segment != nullptr, "expected BondYieldShiftedYieldCurveSegment, this is unexpected");
    auto it = requiredYieldCurveHandles_.find(yieldCurveKey(currency_[index], segment->referenceCurveID()));
    QL_REQUIRE(it != requiredYieldCurveHandles_.end(),
               "Could not find reference curve: " << segment->referenceCurveID());

    // prepare parameters
    auto quoteIDs = segment->quotes();
    QuantLib::ext::shared_ptr<QuantLib::Bond> bond;
    string securityID;
    Date securityMaturityDate;
    Rate bondYield = Null<Real>();
    Real thisDuration = Null<Real>();

    auto engineData = QuantLib::ext::make_shared<EngineData>();
    engineData->setModel("Bond", "DiscountedCashflows");
    engineData->setEngine("Bond", "DiscountingRiskyBondEngine");
    engineData->setEngineParameters("Bond", {{"TimestepPeriod", "3M"}});

    //  needed to link the ibors in case bond is a floater
    std::map<std::string, Handle<YieldTermStructure>> iborCurveMapping;
    for (auto const& c : segment->indexCurves()) {
        auto index = parseIborIndex(c.first);
        auto key = yieldCurveKey(index->currency(), c.second);
        auto y = requiredYieldCurveHandles_.find(key);
        QL_REQUIRE(y != requiredYieldCurveHandles_.end(),
                   "required ibor curve '" << key << "' for iborIndex '" << c.first << "' not provided");
        iborCurveMapping[c.first] = y->second;
    }

    //  needed to project the cpi legs in case bond is inflation-linked (e.g. TIPS)
    std::map<std::string, Handle<ZeroInflationIndex>> inflationIndexMapping;
    for (auto const& c : segment->inflationIndexCurves()) {
        auto key = inflationCurveKey(c.first, c.second);
        auto y = requiredInflationCurveHandles_.find(key);
        QL_REQUIRE(y != requiredInflationCurveHandles_.end(),
                   "required inflation index curve '" << key << "' for inflationIndex '" << c.first
                                                      << "' for bond yield shifted curve");
        inflationIndexMapping[c.first] = y->second;
    }

    auto engineFactory = QuantLib::ext::make_shared<EngineFactory>(
        engineData, QuantLib::ext::make_shared<FittedBondCurveHelperMarket>(iborCurveMapping, inflationIndexMapping),
        std::map<MarketContext, string>(), referenceData_, iborFallbackConfig_);

    QL_REQUIRE(quoteIDs.size() > 0, "at least one bond for shifting of the reference curve required.");

    std::vector<Real> bondYields, bondDurations;

    for (Size b = 0; b < quoteIDs.size(); ++b) {

        QuantLib::ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteIDs[b], asofDate_);

        QL_REQUIRE(marketQuote != nullptr,
                   "no quotes for the bond " << quoteIDs[b].first << " found. this is unexpected");

        QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::BOND &&
                       marketQuote->quoteType() == MarketDatum::QuoteType::PRICE,
                   "Market quote not of type Bond / Price.");
        QuantLib::ext::shared_ptr<BondPriceQuote> bondQuote =
            QuantLib::ext::dynamic_pointer_cast<BondPriceQuote>(marketQuote);
        QL_REQUIRE(bondQuote, "market quote has type bond quote, but can not be casted, this is unexpected.");
        auto m = [](Real x) { return x * 100.0; };
        Handle<Quote> rescaledBondQuote(QuantLib::ext::make_shared<DerivedQuote<decltype(m)>>(bondQuote->quote(), m));

        securityID = bondQuote->securityID();
        QL_REQUIRE(referenceData_ != nullptr, "reference data required to build bond yield shifted curve");

        auto res = BondFactory::instance().build(engineFactory, referenceData_, securityID);
        auto qlInstr = res.bond;
        auto inflationQuoteFactor = res.inflationFactor();

        // skip bonds with settlement date <= curve reference date or which are otherwise non-tradeable
        if (qlInstr->settlementDate() > asofDate_ && QuantLib::BondFunctions::isTradable(*qlInstr)) {

            Date thisMaturity = qlInstr->maturityDate();
            bondYield =
                qlInstr->yield({rescaledBondQuote->value() * inflationQuoteFactor, QuantLib::Bond::Price::Clean},
                               ActualActual(ActualActual::ISDA), Continuous, NoFrequency);

            thisDuration = QuantLib::BondFunctions::duration(
                *qlInstr, InterestRate(bondYield, ActualActual(ActualActual::ISDA), Continuous, NoFrequency),
                Duration::Modified, asofDate_);

            DLOG("found bond " << securityID << ", maturity = " << QuantLib::io::iso_date(thisMaturity)
                               << ", clean price = " << rescaledBondQuote->value() * inflationQuoteFactor
                               << ", yield (cont,act/act) = " << bondYield << ", duration = " << thisDuration);

            bondYields.push_back(bondYield);
            bondDurations.push_back(thisDuration);

            DLOG("calculated duration of the bond " << securityID << " is equal to " << thisDuration)

        } else {

            DLOG("Skipping bond " << securityID << ", with settlement date "
                                  << QuantLib::io::iso_date(qlInstr->settlementDate()) << ", isTradable = "
                                  << std::boolalpha << QuantLib::BondFunctions::isTradable(*qlInstr));
        }
    }

    p_[index] = QuantLib::ext::make_shared<BondYieldShiftedCurveTermStructure>(it->second, bondYields, bondDurations);
}

void YieldCurve::addDeposits(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto depositConvention = conventions->get<DepositConvention>(segment->conventionsID());

    auto depositSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(depositSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing deposits for curve " << curveConfig_[index]->curveID());

    auto pc = segment->pillarChoice();
    for (const auto& quoteId : depositSegment->quotes()) {

        // Check that we have a valid quote.
        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        // Check that the quote is of the correct type.
        auto depositQuote = ext::dynamic_pointer_cast<MoneyMarketQuote>(marketQuote);
        QL_REQUIRE(depositQuote, "Expected market quote (" << marketQuote->name() << ") to be 'MoneyMarketQuote'.");

        // Create a deposit helper if we do.
        auto depositHelper = createDepositHelper(depositQuote, depositConvention, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(depositHelper, pc, "Deposit", marketQuote);

        data.cashflowGenerator = [depositHelper, index, this]() {
            auto cpn = depositHelper->iborCoupon();
            auto ytsh = cpn->iborIndex()->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addDeposits(): ibor index has empty forwarding term structure");

            Leg leg{
                cpn,
                ext::make_shared<SimpleCashFlow>(1.0, cpn->date()),
                ext::make_shared<SimpleCashFlow>(-1.0, asofDate_)
            };
            vector<Leg> legs{ leg };
            vector<bool> isPayer{ false };
            vector<Real> multipliers{ 1.0E6 };
            string baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ *ytsh };
            vector<Real> fxRates{ 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addFutures(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto futureConvention = conventions->get<FutureConvention>(segment->conventionsID());

    auto futureSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(futureSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing futures for curve " << curveConfig_[index]->curveID());

    // Store the cashflow generator function for the future instrument.
    std::function<vector<TradeCashflowReportData>()> cfGenerator;

    // Collect the future price and convexity quotes.
    vector<ext::shared_ptr<MarketDatum>> quotes;
    for (const auto& quoteId : futureSegment->quotes()) {
        if (auto marketQuote = loader_.get(quoteId, asofDate_))
            quotes.push_back(marketQuote);
    }

    auto pc = segment->pillarChoice();
    for (const auto& [_, quote] : organiseFutureQuotes(quotes)) {

        auto const& marketQuote = quote.price;
        if (!marketQuote)
            continue;

        Handle<Quote> convexityQuote;
        if (futureSegment->includeConvexityAdjustment()) {
            QL_REQUIRE(quote.convexityAdjustment, "YieldCurve::addFutures(): missing convexity adjustment quote for "
                << marketQuote->name());
            convexityQuote = quote.convexityAdjustment->quote();
        }

        ext::shared_ptr<RateHelper> helper;
        string helperType;

        // Depending on the index type, we have an overnight index future or a money market future.
        if (auto onIndex = ext::dynamic_pointer_cast<OvernightIndex>(futureConvention->index())) {

            auto futureQuote = ext::dynamic_pointer_cast<OIFutureQuote>(marketQuote);
            QL_REQUIRE(futureQuote, "Expected market quote (" << marketQuote->name() << ") to be 'OIFutureQuote'.");

            auto oiFuturehelper = createOiFutureHelper(asofDate_, futureQuote, convexityQuote,
                futureConvention, onIndex, pc);
            if (!oiFuturehelper)
                continue;

            helper = oiFuturehelper;
            helperType = "Short OI Future";

            Real price = marketQuote->quote()->value();
            cfGenerator = [oiFuturehelper, index, price, this]() {
                // Add notional cashflows for benchmarking purposes. These are not actual paid flows
                // in real trades, but help with reconciliation in calibration reports.

                auto future = oiFuturehelper->future();
                Real impliedRate = 1.0 - oiFuturehelper->impliedQuote() / 100.0;
                Real quotedRate = 1.0 - price / 100.0;
                const DayCounter& dc = future->overnightIndex()->dayCounter();
                Date valueDate = future->valueDate();
                Date maturity = future->maturityDate();

                auto ytsh = future->overnightIndex()->forwardingTermStructure();
                QL_REQUIRE(!ytsh.empty(), "YieldCurve::addFutures(): ibor index has empty forwarding term structure");
                const auto& yts = *ytsh;

                auto cfMaturity = ext::make_shared<SimpleCashFlow>(1.0, maturity);
                auto cfValue = ext::make_shared<SimpleCashFlow>(-1.0, valueDate);

                auto cpn_1 = ext::make_shared<FixedRateCoupon>(maturity, 1.0, impliedRate, dc, valueDate, maturity);
                Leg leg_1{ cpn_1, cfMaturity, cfValue };

                auto cpn_2 = ext::make_shared<FixedRateCoupon>(maturity, 1.0, quotedRate, dc, valueDate, maturity);
                Leg leg_2{ cpn_2, cfMaturity, cfValue };

                vector<Leg> legs{ std::move(leg_1), std::move(leg_2) };
                vector<bool> isPayer{ false, true };
                vector<Real> multipliers{ 1.0E6, 1.0E6 };
                const string& baseCcy = currency_[index].code();
                vector<string> currencies{ baseCcy, baseCcy };
                vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
                vector<Real> fxRates{ 1.0, 1.0 };

                return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                    discountCurves, fxRates, {}, {});
            };

            TLOG("adding OI future helper: price=" << price
                << " start=" << oiFuturehelper->future()->valueDate()
                << " end=" << oiFuturehelper->future()->maturityDate()
                << " nettingType=" << futureConvention->overnightIndexFutureNettingType());

        } else {

            auto futureQuote = ext::dynamic_pointer_cast<MMFutureQuote>(marketQuote);
            QL_REQUIRE(futureQuote, "Expected market quote (" << marketQuote->name() << ") to be 'MMFutureQuote'.");

            // Create a MM future helper
            auto mmFuturehelper = createMmFutureHelper(asofDate_, futureQuote, convexityQuote, futureConvention, pc);
            if (!mmFuturehelper)
                continue;

            helper = mmFuturehelper;
            helperType = "Short MM Future";

            Real price = marketQuote->quote()->value();
            cfGenerator = [mmFuturehelper, index, price, this]() {
                // Add notional cashflows for benchmarking purposes. These are not actual paid flows
                // in real trades, but help with reconciliation in calibration reports.

                Real impliedRate = 1.0 - mmFuturehelper->impliedQuote() / 100.0;
                Real quotedRate = 1.0 - price / 100.0;
                const DayCounter& dc = mmFuturehelper->dayCounter();
                Date earliest = mmFuturehelper->earliestDate();
                Date maturity = mmFuturehelper->maturityDate();
                ext::shared_ptr<YieldTermStructure> yts(mmFuturehelper->termStructure(), QuantLib::null_deleter());

                auto cfMaturity = ext::make_shared<SimpleCashFlow>(1.0, maturity);
                auto cfEarliest = ext::make_shared<SimpleCashFlow>(-1.0, earliest);

                auto cpn_1 = ext::make_shared<FixedRateCoupon>(maturity, 1.0, impliedRate, dc, earliest, maturity);
                Leg leg_1{ cpn_1, cfMaturity, cfEarliest };

                auto cpn_2 = ext::make_shared<FixedRateCoupon>(maturity, 1.0, quotedRate, dc, earliest, maturity);
                Leg leg_2{ cpn_2, cfMaturity, cfEarliest };

                vector<Leg> legs{ std::move(leg_1), std::move(leg_2) };
                vector<bool> isPayer{ false, true };
                vector<Real> multipliers{ 1.0E6, 1.0E6 };
                const string& baseCcy = currency_[index].code();
                vector<string> currencies{ baseCcy, baseCcy };
                vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
                vector<Real> fxRates{ 1.0, 1.0 };

                return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                    discountCurves, fxRates, {}, {});
            };
        }

        // Create the RateHelperData instance and add it to the instruments vector.
        auto data = makeRateHelperData(helper, pc, helperType, marketQuote, 0.01);
        data.cashflowGenerator = cfGenerator;
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addFras(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto fraConvention = conventions->get<FraConvention>(segment->conventionsID());

    auto fraSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(fraSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing FRAs for curve " << curveConfig_[index]->curveID());

    auto pc = segment->pillarChoice();
    for (const auto& quoteId : fraSegment->quotes()) {

        // Check that we have a valid quote.
        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        // Create a FRA helper if we do.
        auto helper = createFraHelper(marketQuote, fraConvention, segment->pillarChoice());

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "FRA", marketQuote);

        data.cashflowGenerator = [helper, index, rate = marketQuote->quote()->value(), this]() {
            auto iborCpn = helper->iborCoupon();
            auto ytsh = iborCpn->iborIndex()->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addFras(): ibor index has empty forwarding term structure");
            const auto& yts = *ytsh;

            Leg floatLeg{
                iborCpn,
                ext::make_shared<SimpleCashFlow>(1.0, iborCpn->date()),
                ext::make_shared<SimpleCashFlow>(-1.0, iborCpn->accrualStartDate())
            };

            auto fixedCpn = ext::make_shared<FixedRateCoupon>(iborCpn->date(), 1.0, rate, iborCpn->dayCounter(),
                iborCpn->accrualStartDate(), iborCpn->accrualEndDate(), iborCpn->referencePeriodStart(),
                iborCpn->referencePeriodEnd());

            Leg fixedLeg{
                fixedCpn,
                ext::make_shared<SimpleCashFlow>(1.0, iborCpn->date()),
                ext::make_shared<SimpleCashFlow>(-1.0, iborCpn->accrualStartDate())
            };

            vector<Leg> legs{ std::move(floatLeg), std::move(fixedLeg) };
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
            vector<Real> fxRates{ 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addOISs(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto oisConvention = conventions->get<OisConvention>(segment->conventionsID());

    auto oisSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(oisSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing overnight indexed swaps for curve " << curveConfig_[index]->curveID());

    // If projection curve ID is not this curve, need to look it up and link the overnight index to it.
    auto [onIndex, onIndexTsGiven] = getIndexWithTs(index, oisConvention->index(), oisSegment->projectionCurveID());

    // BRL CDI overnight needs a specialised rate helper so we use this below to switch
    auto brlCdiIndex = ext::dynamic_pointer_cast<BRLCdi>(onIndex);

    auto pc = segment->pillarChoice();
    for (const auto& quoteId : oisSegment->quotes()) {

        // Check that we have a valid quote
        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto oisQuote = ext::dynamic_pointer_cast<SwapQuote>(marketQuote);
        QL_REQUIRE(oisQuote, "Expected market quote (" << marketQuote->name() << ") to be of type swap.");

        // Variables needed to create `RateHelperData` instance after if branch below.
        ext::shared_ptr<RateHelper> helper;
        ext::shared_ptr<OvernightIndexedSwap> swap;
        string helperType;

        // Create the relevant helper.
        bool datedQuote = false;
        if (brlCdiIndex) {
            auto brlCdihelper = createBrlCdiHelper(oisQuote, oisConvention, brlCdiIndex, onIndexTsGiven,
                discountCurve_[index], discountCurveGiven_[index], pc);
            swap = brlCdihelper->swap();
            helper = brlCdihelper;
            helperType = "OIS BRL-CDI";
        } else if (oisQuote->startDate() == Null<Date>() || oisQuote->maturityDate() == Null<Date>()) {
            auto oishelper = createOisHelper(oisQuote, oisConvention, onIndex, onIndexTsGiven,
                discountCurve_[index], discountCurveGiven_[index], pc);
            swap = oishelper->swap();
            helper = oishelper;
            helperType = "OIS";
        } else {
            auto oishelper = createDatedOisHelper(oisQuote, oisConvention, onIndex, onIndexTsGiven,
                discountCurve_[index], discountCurveGiven_[index], pc);
            swap = oishelper->swap();
            helper = oishelper;
            helperType = "OIS Dated";
            datedQuote = true;
        }

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, helperType, marketQuote);
        data.datedQuote = datedQuote;

        data.cashflowGenerator = [helper, swap, index, this]() {
            const auto& dsc = discountCurveGiven_[index] ? *discountCurve_[index]
                : *swap->iborIndex()->forwardingTermStructure();

            vector<Leg> legs{ swap->fixedLeg(), swap->floatingLeg() };
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            string baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ dsc, dsc };
            vector<Real> fxRates{ 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addSwaps(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto swapConvention = conventions->get<IRSwapConvention>(segment->conventionsID());

    auto swapSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(swapSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing swaps for curve " << curveConfig_[index]->curveID());

    const string& projCurveId = swapSegment->projectionCurveID();
    if (!projCurveId.empty() && projCurveId != curveConfig_[index]->curveID()) {
        QL_FAIL("YieldCurve: while processing swaps for curve " << curveConfig_[index]->curveID()
            << " got projection curve " << projCurveId << ". Solving for discount given projection is not implemented");
    }

    auto pc = segment->pillarChoice();
    bool subPeriodSwaps = swapConvention->hasSubPeriod();

    for (const auto& quoteId : swapSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto swapQuote = ext::dynamic_pointer_cast<SwapQuote>(marketQuote);
        QL_REQUIRE(swapQuote, "Expected market quote (" << marketQuote->name() << ") to be of type swap.");
        QL_REQUIRE(swapQuote->startDate() == Null<Date>(), "YieldCurve: swap quote, " << swapQuote->name()
            << ", has a fixed start date which is not supported for ibor or subperiod swap instruments");

        // Variables needed to create `RateHelperData` instance after if branch below.
        ext::shared_ptr<RateHelper> helper;
        string helperType;
        ext::shared_ptr<IborIndex> iborIndex;
        vector<Leg> legs;
        legs.reserve(2);

        if (subPeriodSwaps) {
            auto swapHelper = createSubPeriodsSwapHelper(swapQuote, swapConvention, discountCurve_[index], pc);
            helper = swapHelper;
            helperType = "Subperiod Swap";

            auto swap = swapHelper->swap();
            iborIndex = swap->floatIndex();
            legs.emplace_back(swap->fixedLeg());
            legs.emplace_back(swap->floatLeg());
        } else {
            auto swapHelper = createSwapHelper(swapQuote, swapConvention, discountCurve_[index], pc);
            helper = swapHelper;
            helperType = "Swap";

            auto swap = swapHelper->swap();
            iborIndex = swap->iborIndex();
            legs.emplace_back(swap->fixedLeg());
            legs.emplace_back(swap->floatingLeg());
        }

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, helperType, marketQuote);

        data.cashflowGenerator = [index, iborIndex = std::move(iborIndex), legs = std::move(legs), this]() {

            auto ytsh = discountCurveGiven_[index] ? discountCurve_[index] : iborIndex->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addSwaps(): ibor index has empty forwarding term structure");
            const auto& yts = *ytsh;

            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
            vector<Real> fxRates{ 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addAverageOISs(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto avgOisConvention = conventions->get<AverageOisConvention>(segment->conventionsID());

    auto avgOisSegment = ext::dynamic_pointer_cast<AverageOISYieldCurveSegment>(segment);
    QL_REQUIRE(avgOisSegment, "YieldCurve: expected a 'AverageOISYieldCurveSegment' while "
        "processing average overnight indexed swaps for curve " << curveConfig_[index]->curveID());

    // If projection curve ID is not this curve, need to look it up and link the overnight index to it.
    auto [onIndex, onIndexTsGiven] = getIndexWithTs(index, avgOisConvention->index(),
        avgOisSegment->projectionCurveID());

    // Average OIS quote is a composite of a swap quote and a basis spread quote. So we expect an even number of quote
    // IDs in the segment. We assume below, with checks, that `i` gives the swap rate and `i + 1` gives the spread.
    const auto& avgOisQuoteIds = avgOisSegment->quotes();
    QL_REQUIRE(avgOisQuoteIds.size() % 2 == 0, "Expected an even number of quotes in average OIS segment but got "
        << avgOisQuoteIds.size() << " for curve " << curveConfig_[index]->curveID());

    auto pc = segment->pillarChoice();
    for (Size i = 0; i < avgOisQuoteIds.size(); i += 2) {

        // Firstly, the swap rate quote. We continue if we don't have it.
        ext::shared_ptr<MarketDatum> swapMd = loader_.get(avgOisQuoteIds[i], asofDate_);
        if (!swapMd)
            continue;

        // Validation for the swap quote.
        auto swapQuote = ext::dynamic_pointer_cast<SwapQuote>(swapMd);
        QL_REQUIRE(swapQuote, "Market quote, " << swapMd->name() << ", not of type swap in average OIS segment.");
        QL_REQUIRE(swapQuote->startDate() == Null<Date>(), "Swap quote (" << swapMd->name() << ") with fixed start "
            "date is not supported for average ois instrument");

        // Secondly, the basis spread quote. We continue if we don't have it.
        ext::shared_ptr<MarketDatum> spreadMd = loader_.get(avgOisQuoteIds[i + 1], asofDate_);
        if (!spreadMd)
            continue;

        // Validation for the spread quote.
        auto spreadQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(spreadMd);
        QL_REQUIRE(spreadQuote, "Market quote, " << spreadMd->name() << ", not of type basis in average OIS segment.");

        // Create the average OIS helper.
        auto helper = createAverageOisHelper(swapQuote, spreadQuote, avgOisConvention, onIndex, onIndexTsGiven,
            discountCurve_[index], discountCurveGiven_[index], pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "Average OIS", spreadQuote);

        data.cashflowGenerator = [helper, index, this]() {

            auto swap = helper->averageOIS();
            const auto& dsc = discountCurveGiven_[index] ? *discountCurve_[index]
                : *swap->overnightIndex()->forwardingTermStructure();

            vector<Leg> legs{ swap->fixedLeg(), swap->overnightLeg(), helper->spreadLeg() };
            vector<bool> isPayer{ false, true, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6, 1.0E6 };
            string baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ dsc, dsc, dsc };
            vector<Real> fxRates{ 1.0, 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addTenorBasisSwaps(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto tbsConvention = conventions->get<TenorBasisSwapConvention>(segment->conventionsID());

    auto tbsSegment = ext::dynamic_pointer_cast<TenorBasisYieldCurveSegment>(segment);
    QL_REQUIRE(tbsSegment, "YieldCurve: expected a 'TenorBasisYieldCurveSegment' while "
        "processing tenor basis swaps for curve " << curveConfig_[index]->curveID());

    // Link pay and receive indices to their associated yield term structures, if given.
    auto [recIndex, recIndexTsGiven] = getIndexWithTs(index, tbsConvention->receiveIndex(),
        tbsSegment->receiveProjectionCurveID());
    auto [payIndex, payIndexTsGiven] = getIndexWithTs(index, tbsConvention->payIndex(),
        tbsSegment->payProjectionCurveID());

    auto pc = segment->pillarChoice();
    for (const auto& quoteId : tbsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto tbsQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(marketQuote);
        QL_REQUIRE(tbsQuote, "Expected market quote (" << marketQuote->name() << ") to be of type basis swap.");

        auto helper = createTenorBasisSwapHelper(tbsQuote, tbsConvention, discountCurve_[index],
            discountCurveGiven_[index], payIndex, payIndexTsGiven, recIndex, recIndexTsGiven, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "Tenor Basis Swap", marketQuote);

        data.cashflowGenerator = [helper, recIndex, payIndex, index, this]() {

            // The tenor basis swap helper may have an empty discount curve.
            // Prefer discount, then receive projection, then pay projection.
            Handle<YieldTermStructure> ytsh = helper->discountHandle();
            if (ytsh.empty())
                ytsh = recIndex->forwardingTermStructure();
            if (ytsh.empty())
                ytsh = payIndex->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addTenorBasisSwap(): all yield term structure handles empty.");
            const auto& yts = *ytsh;

            vector<Leg> legs{helper->swap()->recLeg(), helper->swap()->payLeg()};
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
            vector<Real> fxRates{ 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addTenorBasisTwoSwaps(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto tbsConvention = conventions->get<TenorBasisTwoSwapConvention>(segment->conventionsID());

    auto tbsSegment = ext::dynamic_pointer_cast<TenorBasisYieldCurveSegment>(segment);
    QL_REQUIRE(tbsSegment, "YieldCurve: expected a 'TenorBasisYieldCurveSegment' while "
        "processing tenor basis swaps for curve " << curveConfig_[index]->curveID());

    // Link short and long indices to their associated yield term structures, if given.
    auto [shortIndex, shortIndexTsGiven] = getIndexWithTs(index, tbsConvention->shortIndex(),
        tbsSegment->receiveProjectionCurveID());
    auto [longIndex, longIndexTsGiven] = getIndexWithTs(index, tbsConvention->longIndex(),
        tbsSegment->payProjectionCurveID());

    auto pc = segment->pillarChoice();
    for (const auto& quoteId : tbsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto tbsQuote = ext::dynamic_pointer_cast<BasisSwapQuote>(marketQuote);
        QL_REQUIRE(tbsQuote, "Expected market quote (" << marketQuote->name() << ") to be of type basis swap.");

        auto helper = createBasisTwoSwapHelper(tbsQuote, tbsConvention, discountCurve_[index],
            discountCurveGiven_[index], shortIndex, shortIndexTsGiven, longIndex, longIndexTsGiven, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "Tenor Basis Two Swaps", marketQuote);

        data.cashflowGenerator = [helper, shortIndex, longIndex, index, this]() {

            // The tenor basis swap helper may have an empty discount curve.
            // Prefer discount, then short projection, then long projection.
            Handle<YieldTermStructure> ytsh = helper->discountHandle();
            if (ytsh.empty())
                ytsh = shortIndex->forwardingTermStructure();
            if (ytsh.empty())
                ytsh = longIndex->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addTenorBasisSwap(): all yield term structure handles empty.");
            const auto& yts = *ytsh;

            vector<Leg> legs{
                helper->longSwap()->fixedLeg(),
                helper->longSwap()->floatingLeg(),
                helper->shortSwap()->fixedLeg(),
                helper->shortSwap()->floatingLeg()
            };
            vector<bool> isPayer{ false, true, true, false };
            vector<Real> multipliers{ 1.0E6, 1.0E6, 1.0E6, 1.0E6 };
            const string& baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy, baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts, yts, yts };
            vector<Real> fxRates{ 1.0, 1.0, 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addBMABasisSwaps(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto bmaConvention = conventions->get<BMABasisSwapConvention>(segment->conventionsID());

    auto bmaSegment = ext::dynamic_pointer_cast<SimpleYieldCurveSegment>(segment);
    QL_REQUIRE(bmaSegment, "YieldCurve: expected a 'SimpleYieldCurveSegment' while "
        "processing BMA basis swaps for curve " << curveConfig_[index]->curveID());

    // BMA index linked to this curve that we will bootstrap as its projection curve.
    auto bmaIndex = dynamic_pointer_cast<BMAIndexWrapper>(bmaConvention->bmaIndex()->clone(h_[index]));

    // Ibor index for the Ibor index leg.
    string indexCurveSpec = yieldCurveKey(currency_[index], bmaSegment->projectionCurveID());
    auto it = requiredYieldCurveHandles_.find(indexCurveSpec);
    QL_REQUIRE(it != requiredYieldCurveHandles_.end(), "The index projection curve, " << indexCurveSpec
        << ", required in the building of the curve, " << curveSpec_[index]->name() << ", was not found.");
    auto iborIndex = bmaConvention->index()->clone(it->second);

    auto pc = segment->pillarChoice();
    const auto& bmaBasisQuoteIds = bmaSegment->quotes();

    for (const auto& quoteId : bmaBasisQuoteIds) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto bmaQuote = ext::dynamic_pointer_cast<BMASwapQuote>(marketQuote);
        QL_REQUIRE(bmaQuote, "Expected market quote (" << marketQuote->name() << ") to be of type BMA swap.");
        QL_REQUIRE(marketQuote->quoteType() == MarketDatum::QuoteType::RATIO, "Expected market quote ("
            << marketQuote->name() << ") to be of quote type ratio.");

        auto helper = createBmaSwapHelper(bmaQuote, bmaConvention, discountCurve_[index], bmaIndex, iborIndex, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "SIFMA Swap", marketQuote);

        data.cashflowGenerator = [helper, index, this]() {

            auto swap = helper->swap();
            auto ytsh = discountCurveGiven_[index] ? discountCurve_[index]
                : swap->bmaIndex()->forwardingTermStructure();
            QL_REQUIRE(!ytsh.empty(), "YieldCurve::addTenorBasisSwap(): all yield term structure handles empty.");
            const auto& yts = *ytsh;

            vector<Leg> legs{ swap->indexLeg(), swap->bmaLeg() };
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = currency_[index].code();
            vector<string> currencies{ baseCcy, baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ yts, yts };
            vector<Real> fxRates{ 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addFXForwards(const std::size_t index, const QuantLib::ext::shared_ptr<YieldCurveSegment>& segment,
                               vector<RateHelperData>& instruments) {

    DLOG("YieldCurve::addFXForwards(), create FX forward quotes and helpers");

    // Store yield curve name for warning messages below.
    string curveName = curveSpec_[index]->name();

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto fxConvention = conventions->get<FXConvention>(segment->conventionsID());

    auto fxForwardSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(fxForwardSegment, "YieldCurve: expected a 'CrossCcyYieldCurveSegment' while "
        "processing FX forwards for curve " << curveName);

    // Need to retrieve the discount curve, `knownDiscountCurve`, in the other currency, `knownCurrency`.
    Currency knownCurrency;
    if (currency_[index] == fxConvention->sourceCurrency()) {
        knownCurrency = fxConvention->targetCurrency();
    } else if (currency_[index] == fxConvention->targetCurrency()) {
        knownCurrency = fxConvention->sourceCurrency();
    } else {
        QL_FAIL("One of the currencies in the FX forward bootstrap "
                "instruments needs to match the yield curve currency.");
    }
    auto knownDiscountCurve = getDiscountCurve(index, fxForwardSegment->foreignDiscountCurveID(), knownCurrency);

    // Need to retrieve the market FX spot rate
    const string& spotRateID = fxForwardSegment->spotRateID();
    auto fxSpotMarketDatum = getFxSpotQuote(spotRateID, asofDate_, loader_, fxTriangulation_);
    Currency fxSpotSourceCcy = parseCurrency(fxSpotMarketDatum->unitCcy());
    Currency fxSpotTargetCcy = parseCurrency(fxSpotMarketDatum->ccy());

    // Create a RelinkableHandle from the spot quote.
    // Need to use this everywhere we need a spot quote below to ensure that relinking works correctly later.
    FxSpotInfo fxSpotInfo = getFxSpotInfo(index, fxSpotMarketDatum);
    const auto& fxSpotQh = fxSpotInfo.quote;
    const auto& [fxSpotForCcy, fxSpotDomCcy] = fxSpotInfo.pair;

    // Determine the spot date and the start and end date of the short FX swaps i.e. ON, TN and SN.
    ShortFxSwapDates fxSwapDates = generateShortFxDates(*fxConvention, asofDate_);
    const Date& spotDate = fxSwapDates.spotDate;
    const Date& tnStartDate = fxSwapDates.tnDates.startDate;
    const Date& tnEndDate = fxSwapDates.tnDates.endDate;
    const Date& snStartDate = fxSwapDates.snDates.startDate;
    const Date& snEndDate = fxSwapDates.snDates.endDate;

    // We may not have ON dates so the logic below needs to check first.
    const auto& onDates = fxSwapDates.onDates;

    // What we use for the settlement calendar depends on whether the FX convention is legacy or new.
    Calendar settlementCalendar;
    if (const auto& sc = fxConvention->settlementConvention())
        // New
        settlementCalendar = sc->settlementCalendar();
    else
        // Legacy
        settlementCalendar = fxConvention->advanceCalendar();

    // In general, tenors >= 1W are relative to spot for FX forwards. We continue to support the case of spot relative 
    // being false for backward compatibility. Using the reference date vs. the adjusted reference date is open to 
    // debate but because the legacy code used the adjusted reference date when spot relative is false, we keep that.
    // If necessary, we can add an additional flag to FXConvention for this.
    Date referenceDate = fxConvention->spotRelative() ? fxSwapDates.spotDate : settlementCalendar.adjust(asofDate_);

    // Configured quotes and whether they are optional or not.
    const auto& fxForwardQuoteIDs = fxForwardSegment->quotes();

    // If present in the curve config, store the ON, TN and SN quotes if the loader has them.
    using FXTenor = FXForwardQuote::FxFwdString;
    map<FXTenor, pair<Size, ext::shared_ptr<FXForwardQuote>>> shortFxCache;
    for (Size i = 0; i < fxForwardQuoteIDs.size(); i++) {
        if (auto q = ext::dynamic_pointer_cast<FXForwardQuote>(loader_.get(fxForwardQuoteIDs[i], asofDate_))) {
            if ((onDates && matchFxFwdDate(q->term(), onDates->endDate))
                || matchFxFwdStringTerm(q->term(), FXTenor::ON))
                shortFxCache.emplace(FXTenor::ON, std::make_pair(i, q));
            else if (matchFxFwdDate(q->term(), tnEndDate) || matchFxFwdStringTerm(q->term(), FXTenor::TN))
                shortFxCache.emplace(FXTenor::TN, std::make_pair(i, q));
            else if (matchFxFwdDate(q->term(), snEndDate) || matchFxFwdStringTerm(q->term(), FXTenor::SN))
                shortFxCache.emplace(FXTenor::SN, std::make_pair(i, q));
        }
    }

    // If we have both a TN and a SN quote and their dates are the same, mark one of them to be skipped.
    set<Size> indicesToSkip;
    if (fxSwapDates.tnDates == fxSwapDates.snDates) {
        auto tnIt = shortFxCache.find(FXTenor::TN);
        auto snIt = shortFxCache.find(FXTenor::SN);
        if (tnIt != shortFxCache.end() && snIt != shortFxCache.end()) {
            bool preferTn = fxForwardSegment->preferTnOverSn();
            WLOG("YieldCurve: TN and SN dates (" << io::iso_date(tnStartDate) << ", " << io::iso_date(tnEndDate)
                << ") are the same. Will skip " << (preferTn ? "SN" : "TN") << " because 'preferTnOverSn' is "
                << std::boolalpha << preferTn << " for yield curve " << curveName << ".");
            indicesToSkip.insert(preferTn ? snIt->second.first : tnIt->second.first);
        }
    }

    // If we have both an ON and a SN quote and their dates are the same, mark one of them to be skipped.
    if (onDates && *onDates == fxSwapDates.snDates) {
        auto onIt = shortFxCache.find(FXTenor::ON);
        auto snIt = shortFxCache.find(FXTenor::SN);
        if (onIt != shortFxCache.end() && snIt != shortFxCache.end()) {
            bool preferOn = fxForwardSegment->preferOnOverSn();
            WLOG("YieldCurve: ON and SN dates (" << io::iso_date(snStartDate) << ", " << io::iso_date(snEndDate)
                << ") are the same. Will skip " << (preferOn ? "SN" : "ON") << " because 'preferOnOverSn' is "
                << std::boolalpha << preferOn << " for yield curve " << curveName << ".");
            indicesToSkip.insert(preferOn ? snIt->second.first : onIt->second.first);
        }
    }

    // If the market provides an overnight FX forward quote but we have disallowed it via null ON dates, skip it.
    if (auto onIt = shortFxCache.find(FXTenor::ON); onIt != shortFxCache.end() && !onDates) {
        indicesToSkip.insert(onIt->second.first);
        WLOG("YieldCurve: an ON quote is given in the market data but we will skip it as no ON instrument "
            "should exist on this date for yield curve " << curveName << ".");
    }

    // Small helper for the check in the loop below.
    auto matchesIdx = [&shortFxCache](FXTenor tenor, Size i)
    {
        if (auto it = shortFxCache.find(tenor); it != shortFxCache.end())
            return i == it->second.first;
        return false;
    };

    // Helper to make an FX swap quote used in the loop below.
    // Use when fxForwardQuote has a maturity > spot.
    Real pointsFactor = fxConvention->pointsFactor();
    auto makeFxPointsQuote = [fxSpotQh, pointsFactor](
        const ext::shared_ptr<FXForwardQuote>& fxForwardQuote, bool reverse = false) -> Handle<Quote>
    {
        if (fxForwardQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
            if (reverse)
                return Handle<Quote>(makeCompositeQuotePtr(fxSpotQh, fxForwardQuote->quote(), std::minus<>{}));
            else
                return Handle<Quote>(makeCompositeQuotePtr(fxForwardQuote->quote(), fxSpotQh, std::minus<>{}));
        }

        auto scalePoints = [pointsFactor](Real fwdValue) { return fwdValue / pointsFactor; };
        return Handle<Quote>(makeDerivedQuotePtr(fxForwardQuote->quote(), scalePoints));
    };

    // Used to scale an fxForwardQuote that we know is in points.
    auto scaleFxPointsQuote = [pointsFactor](const ext::shared_ptr<FXForwardQuote>& fxForwardQuote) -> Handle<Quote>
    {
        auto scalePoints = [pointsFactor](Real fwdValue) { return fwdValue / pointsFactor; };
        return Handle<Quote>(makeDerivedQuotePtr(fxForwardQuote->quote(), scalePoints));
    };

    // Needed in the creation of the helpers below.
    bool isFxBaseCurrencyCollateralCurrency = knownCurrency == fxSpotSourceCcy;
    auto pillarToUse = pillarChoice(segment->pillarChoice());

    for (Size i = 0; i < fxForwardQuoteIDs.size(); i++) {

        // If this `i` was marked to skip above due to TN and SN or ON and SN dates being equal, skip it.
        if (indicesToSkip.contains(i))
            continue;

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(fxForwardQuoteIDs[i], asofDate_);

        // If quote was optional and not found, skip to next quote.
        if (!marketQuote)
            continue;

        // Check that we have a valid FX forward quote.
        QL_REQUIRE(marketQuote->instrumentType() == MarketDatum::InstrumentType::FX_FWD,
            "Market quote not of type FX forward.");
        auto fxForwardQuote = ext::dynamic_pointer_cast<FXForwardQuote>(marketQuote);
        QL_REQUIRE(fxSpotForCcy == fxForwardQuote->unitCcy() && fxSpotDomCcy == fxForwardQuote->ccy(),
            "Currency mismatch between spot \"" << spotRateID << "\" and fwd \"" << fxForwardQuoteIDs[i].first << "\"");

        // The FX swap helper that we create below expects forward points. Create the points quote using the helper.
        // Handle<Quote> fxPointsQuote = makeFxPointsQuote(fxForwardQuote);

        // For proper control of the dates, we populate them here and use the FX swap date based helper.
        Date fxSwapStartDate;
        Date fxSwapEndDate;

        // The QuantLib FX swap helper expects a "spot" quote that is the outright FX for the near leg of the FX swap.
        // In addition it expects a forward points quote such that when the points are added to the "spot" quote, it 
        // gives the outright FX for the far leg of the FX swap.
        // This makes sense for FX swaps with a maturity greater than the spot date.
        // For FX swaps where the true spot quote (e.g. CAD/USD with T+1, EUR/USD with T+2) is effectively the far leg, 
        // e.g. ON FX swaps, TN FX swaps where spot is T + 2, we need to create a "spot" quote to feed to the FX swap 
        // rate helper i.e. the near leg outright. We do this by using the true spot quote and the short FX swap 
        // (i.e ON if it exists & possibly TN) points.
        Handle<Quote> nearLegOutright;
        Handle<Quote> fxPointsQuote;

        if (matchesIdx(FXTenor::ON, i)) {
            // Deal with the ON quote. Note `onIndex` not being Null<Size>() implies that `onDates` is populated.
            const Date& onStartDate = onDates->startDate;
            const Date& onEndDate = onDates->endDate;

            // Two paths, the ON quote is an outright price quote else it is treated as a points quote.
            if (fxForwardQuote->quoteType() == MarketDatum::QuoteType::PRICE) {

                // We know in this branch that the ON quote is an outright FX rate for settlement today.
                nearLegOutright = fxForwardQuote->quote();

                if (spotDate == onStartDate) {
                    // This should only happen when spot days is 0. Unlikely case in practice.
                    // In this case the ON outright and the spot are the FX rate for settlement today => skip ON.
                    WLOG("YieldCurve: will not use ON quote, because the spot date, " << io::iso_date(spotDate) <<
                        ", equals the ON start date, " << io::iso_date(onStartDate) << " and the ON is outright "
                        "for yield curve " << curveName << " .");
                    continue;
                } else if (spotDate == onEndDate) {
                    // Points is spot quote - ON outright quote i.e. reverse set to true in `makeFxPointsQuote` call.
                    fxPointsQuote = makeFxPointsQuote(fxForwardQuote, true);
                } else if (spotDate == tnEndDate) {
                    // We need a TN quote to create the FX points i.e. via TN quote outright - this ON quote outright.
                    auto itTn = shortFxCache.find(FXTenor::TN);
                    if (itTn == shortFxCache.end()) {
                        WLOG("YieldCurve: cannot use ON quote, because the spot date, " << io::iso_date(spotDate) <<
                            ", equals the TN end date, " << io::iso_date(tnEndDate) << ", but there is no TN quote "
                            "for yield curve " << curveName << ".");
                        continue;
                    }
                    const auto& tnQuote = itTn->second.second;

                    if (tnQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
                        // Points is TN outright quote - ON outright quote.
                        auto quotePtr = makeCompositeQuotePtr(tnQuote->quote(), nearLegOutright, std::minus<>{});
                        fxPointsQuote = Handle<Quote>(quotePtr);
                    } else {
                        // If the TN quote is a points quote.
                        Handle<Quote> tnPointsQuote = scaleFxPointsQuote(tnQuote);

                        // TOM outright is spot quote - TN points quote.
                        auto tomQuotePtr = makeCompositeQuotePtr(fxSpotQh, tnPointsQuote, std::minus<>{});
                        Handle<Quote> tomQuoteH(tomQuotePtr);

                        // Points is TN outright quote - ON outright quote.
                        auto quotePtr = makeCompositeQuotePtr(tomQuoteH, nearLegOutright, std::minus<>{});
                        fxPointsQuote = Handle<Quote>(quotePtr);
                    }
                } else {
                    WLOG("YieldCurve: cannot use ON outright quote because cannot generate ON points "
                        "from spot date (" << io::iso_date(spotDate) << "), TN dates (" << io::iso_date(tnStartDate)
                        << ", " << io::iso_date(tnEndDate) << ") and ON dates (" << io::iso_date(onStartDate)
                        << ", " << io::iso_date(onEndDate) << ") for yield curve " << curveName << ".");
                    continue;
                }

            } else {

                // We know in this branch that the ON quote is in points.
                fxPointsQuote = scaleFxPointsQuote(fxForwardQuote);

                if (spotDate == onStartDate) {
                    // This should only happen when spot days is 0. Unlikely case in practice.
                    nearLegOutright = fxSpotQh;
                } else if (spotDate == onEndDate) {
                    // Create a near leg outright FX rate, i.e. FX rate for settlement today, by subtracting the ON 
                    // points quote from the FX spot quote.
                    auto quotePtr = makeCompositeQuotePtr(fxSpotQh, fxPointsQuote, std::minus<>{});
                    nearLegOutright = Handle<Quote>(quotePtr);
                } else if (spotDate == tnEndDate) {
                    // We need a TN quote to create a near leg FX rate.
                    auto itTn = shortFxCache.find(FXTenor::TN);
                    if (itTn == shortFxCache.end()) {
                        WLOG("YieldCurve: cannot use ON quote, because the spot date, " << io::iso_date(spotDate) <<
                            ", equals the TN end date, " << io::iso_date(tnEndDate) << ", but there is no TN quote "
                            "for yield curve " << curveName << ".");
                        continue;
                    }
                    const auto& tnQuote = itTn->second.second;

                    if (tnQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
                        // If the TN quote is an outright FX rate quote for settlment TOM.
                        // Near leg outright, i.e. for settlement today, is created by subtracting the ON points quote 
                        // from the TOM outright quote.
                        auto quotePtr = makeCompositeQuotePtr(tnQuote->quote(), fxPointsQuote, std::minus<>{});
                        nearLegOutright = Handle<Quote>(quotePtr);
                    } else {
                        // If the TN quote is a points quote.
                        Handle<Quote> tnPointsQuote = scaleFxPointsQuote(tnQuote);

                        // Create composite quote which is the sum of the ON points and TN points quote.
                        auto sumQuotePtr = makeCompositeQuotePtr(fxPointsQuote, tnPointsQuote, std::plus<>{});
                        Handle<Quote> sumQuoteH(sumQuotePtr);

                        // Now create the near leg outright = spot quote - [ON + TN] quote.
                        auto quotePtr = makeCompositeQuotePtr(fxSpotQh, sumQuoteH, std::minus<>{});
                        nearLegOutright = Handle<Quote>(quotePtr);
                    }
                } else {
                    WLOG("YieldCurve: cannot use ON quote because cannot generate an FX rate for settlement today "
                        "from spot date (" << io::iso_date(spotDate) << "), TN dates (" << io::iso_date(tnStartDate)
                        << ", " << io::iso_date(tnEndDate) << ") and ON dates (" << io::iso_date(onStartDate)
                        << ", " << io::iso_date(onEndDate) << ") for yield curve " << curveName << ".");
                    continue;
                }

            }

            // Populate the FX swap helper dates.
            fxSwapStartDate = onStartDate;
            fxSwapEndDate = onEndDate;

        } else if (matchesIdx(FXTenor::TN, i)) {
            // Deal with the TN quote.

            // Two paths, the TN quote is an outright price quote else it is treated as a points quote.
            if (fxForwardQuote->quoteType() == MarketDatum::QuoteType::PRICE) {

                // We know in this branch that the TN quote is an outright FX rate for settlement TOM.
                if (tnEndDate == spotDate) {
                    nearLegOutright = fxForwardQuote->quote();
                    // Points is spot quote - TN outright quote i.e. reverse set to true in `makeFxPointsQuote` call.
                    fxPointsQuote = makeFxPointsQuote(fxForwardQuote, true);
                } else if (tnEndDate < spotDate) {
                    WLOG("YieldCurve: cannot add TN outright quote because its end date, " << io::iso_date(tnEndDate) <<
                        ", is before the spot date, " << io::iso_date(spotDate) <<
                        " for yield curve " << curveName << ".");
                    continue;
                } else {
                    // If TN end date is after spot, we use the FX spot quote as the near leg outright.
                    nearLegOutright = fxSpotQh;
                    // Points is TN outright quote - spot quote.
                    fxPointsQuote = makeFxPointsQuote(fxForwardQuote);
                }

            } else {

                // We know in this branch that the TN quote is in points.
                fxPointsQuote = scaleFxPointsQuote(fxForwardQuote);

                if (tnEndDate == spotDate) {
                    // If a TN points quote is provided, it is generally from TOM to spot. Deal with this case here.
                    // Create a near leg outright FX rate, i.e. FX rate for settlement TOM (next available settlement 
                    // date for the pair after today) by subtracting the TN points quote from the FX spot quote.
                    auto quotePtr = makeCompositeQuotePtr(fxSpotQh, fxPointsQuote, std::minus<>{});
                    nearLegOutright = Handle<Quote>(quotePtr);
                } else if (tnEndDate < spotDate) {
                    WLOG("YieldCurve: cannot add TN quote because its end date, " << io::iso_date(tnEndDate) <<
                        ", is before the spot date, " << io::iso_date(spotDate) <<
                        " for yield curve " << curveName << ".");
                    continue;
                } else {
                    // If TN end date is after spot, we use the FX spot quote as the near leg outright.
                    nearLegOutright = fxSpotQh;
                }

            }

            // Populate the FX swap helper dates.
            fxSwapStartDate = tnStartDate;
            fxSwapEndDate = tnEndDate;

        } else if (matchesIdx(FXTenor::SN, i)) {

            nearLegOutright = fxSpotQh;
            fxPointsQuote = makeFxPointsQuote(fxForwardQuote);

            // Populate the FX swap helper dates using the known SN dates.
            fxSwapStartDate = snStartDate;
            fxSwapEndDate = snEndDate;

        } else {

            // "Standard" FX swap or forward i.e. not an ON, TN or SN.
            nearLegOutright = fxSpotQh;
            fxPointsQuote = makeFxPointsQuote(fxForwardQuote);

            // Calculate the FX swap helper dates.
            // As noted above, referenceDate will in general be spot since FX forwards are generally spot relative.
            fxSwapStartDate = referenceDate;
            const auto& fxFwdTerm = fxForwardQuote->term();
            if (isFxFwdDateBased(fxFwdTerm)) {
                // If an explicit maturity date is supplied for the FX forward quote.
                fxSwapEndDate = fxFwdQuoteDate(fxFwdTerm);
            } else {
                Period fxFwdTenor = fxFwdQuoteTenor(fxFwdTerm);
                fxSwapEndDate = settlementCalendar.advance(referenceDate, fxFwdTenor,
                    fxConvention->convention(), fxConvention->endOfMonth());
            }
        }

        // If we get to here and the FX swap helper dates are not populated, it's an error.
        QL_REQUIRE(fxSwapStartDate != Date(), "YieldCurve: unexpected empty FX swap start date while "
            "adding FX forward quotes.");
        QL_REQUIRE(fxSwapEndDate != Date(), "YieldCurve: unexpected empty FX swap end date while "
            "adding FX forward quotes.");

        // The quote handles should be populated also.
        QL_REQUIRE(!nearLegOutright.empty(), "YieldCurve: unexpected empty FX swap near leg outright FX "
            "quote while adding FX forward quotes.");
        QL_REQUIRE(!fxPointsQuote.empty(), "YieldCurve: unexpected empty FX swap points quote "
            "while adding FX forward quotes.");

        // Populate the FX swap helper.
        ext::shared_ptr<RateHelper> fxSwapHelper = ext::make_shared<FxSwapRateHelper>(fxPointsQuote, nearLegOutright,
            fxSwapStartDate, fxSwapEndDate, isFxBaseCurrencyCollateralCurrency, knownDiscountCurve, pillarToUse);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(fxSwapHelper, segment->pillarChoice(), "FX Forward", marketQuote);
        data.datedQuote = isFxFwdDateBased(fxForwardQuote->term());

        data.cashflowGenerator = [fxSwapHelper, knownCurrency, knownDiscountCurve, fxSpotSourceCcy,
            fxSpotTargetCcy, nearLegOutright, asofDate = asofDate_]()
        {
            ext::shared_ptr<YieldTermStructure> forCurve;
            ext::shared_ptr<YieldTermStructure> domCurve;
            if (knownCurrency == fxSpotSourceCcy) {
                forCurve = *knownDiscountCurve;
                domCurve = ext::shared_ptr<YieldTermStructure>(fxSwapHelper->termStructure(), null_deleter());
            } else {
                forCurve = ext::shared_ptr<YieldTermStructure>(fxSwapHelper->termStructure(), null_deleter());
                domCurve = *knownDiscountCurve;
            }

            Date ld = fxSwapHelper->latestDate();
            Real domAmount = fxSwapHelper->impliedQuote() + nearLegOutright->value();
            Leg forCf = { ext::make_shared<SimpleCashFlow>(1.0, ld) };
            Leg domCf = { ext::make_shared<SimpleCashFlow>(domAmount, ld) };

            // Arguments for the function call below.
            vector<Leg> legs{ forCf, domCf };
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            string baseCcy = fxSpotTargetCcy.code();
            vector<string> currencies{ fxSpotSourceCcy.code(), baseCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ forCurve, domCurve };
            Date ed = fxSwapHelper->earliestDate();
            Real fxRate = nearLegOutright->value() * domCurve->discount(ed) / forCurve->discount(ed);
            vector<Real> fxRates{ fxRate, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }

    DLOG("YieldCurve::addFXForwards() done");
}

void YieldCurve::addCrossCcyBasisSwaps(const std::size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    // Note: in naming below, "this curve currency" refers to the currency of the yield curve being built using the 
    // cross currency basis swap configuration. It is labelled "Domestic" in the configuration e.g. 
    // "ProjectionCurveDomestic". The "other curve currency" refers to the other currency in the cross currency basis 
    // swap. It is labelled "Foreign" in the configuration e.g. "ProjectionCurveForeign".

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto ccbsConvention = conventions->get<CrossCcyBasisSwapConvention>(segment->conventionsID());

    auto ccbsSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(ccbsSegment, "YieldCurve: expected a 'CrossCcyYieldCurveSegment' while "
        "processing cross currency basis swaps for curve " << curveConfig_[index]->curveID());

    // Is this yield curve on the flat side or spread side
    const auto& thisCurveCcy = currency_[index];
    bool thisCurveIsFlatLeg = thisCurveCcy == ccbsConvention->flatIndex()->currency();

    // Need to retrieve the market FX spot rate
    auto fxSpotMarketDatum = getFxSpotQuote(ccbsSegment->spotRateID(), asofDate_, loader_, fxTriangulation_);
    Currency fxSpotForCcy = parseCurrency(fxSpotMarketDatum->unitCcy());
    Currency fxSpotDomCcy = parseCurrency(fxSpotMarketDatum->ccy());

    // Create a RelinkableHandle from the spot quote.
    // Need to use this everywhere we need a spot quote below to ensure that relinking works correctly later.
    FxSpotInfo fxSpotInfo = getFxSpotInfo(index, fxSpotMarketDatum);
    const auto& fxSpotQh = fxSpotInfo.quote;

    // Need to retrieve the discount curve for the other currency leg in the cross currency basis swap.
    const Currency& otherCcy = fxSpotForCcy == thisCurveCcy ? fxSpotDomCcy : fxSpotForCcy;
    auto otherDisc = getDiscountCurve(index, ccbsSegment->foreignDiscountCurveID(), otherCcy);

    // Need to retrieve the projection curve for the other currency leg in the cross currency basis swap.
    // If its ID is empty, set it equal to the other currency discount curve.
    auto otherIndex = thisCurveIsFlatLeg ? ccbsConvention->spreadIndex() : ccbsConvention->flatIndex();
    otherIndex = getIndexWithTs(index, otherIndex, ccbsSegment->foreignProjectionCurveID(), otherDisc);

    // Link the index projection curve on this curve's currency leg of the xccy basis swap if required.
    auto thisIndex = thisCurveIsFlatLeg ? ccbsConvention->flatIndex() : ccbsConvention->spreadIndex();
    thisIndex = getIndexWithTs(index, thisIndex, ccbsSegment->domesticProjectionCurveID()).first;

    // Get FX spot convention and date.
    auto fxConvention = getFxConvention(fxSpotForCcy.code() + fxSpotDomCcy.code());
    Date fxSpotDate = spotDate(*fxConvention, asofDate_);

    if (ccbsConvention->isResettable()) {
        addCrossCcyResettingBasisSwaps(index, ccbsSegment, ccbsConvention, fxSpotInfo, fxConvention, fxSpotDate,
            thisCurveIsFlatLeg, thisIndex, otherDisc, otherIndex, instruments);
    } else {
        addCrossCcyNonResettingBasisSwaps(index, ccbsSegment, ccbsConvention, fxSpotQh, fxSpotDomCcy,
            fxSpotForCcy, fxConvention, fxSpotDate, thisCurveIsFlatLeg, thisIndex, otherDisc, otherIndex, instruments);
    }
}

void YieldCurve::addCrossCcyNonResettingBasisSwaps(const Size index,
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
    const Handle<Quote>& fxSpotQuote,
    const Currency& fxSpotDomCcy,
    const Currency& fxSpotForCcy,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Date& fxSpotDate,
    bool thisCurveIsFlatLeg,
    const ext::shared_ptr<IborIndex>& thisIndex,
    const Handle<YieldTermStructure>& otherDisc,
    const ext::shared_ptr<IborIndex>& otherIndex,
    vector<RateHelperData>& instruments) {

    // Arrange the flat and spread indices for use in the helper based on `thisCurveIsFlatLeg` value.
    const auto& flatIndex = thisCurveIsFlatLeg ? thisIndex : otherIndex;
    const auto& spreadIndex = thisCurveIsFlatLeg ? otherIndex : thisIndex;

    // Arrange the flat and spread discount curves for use in the helper based on `thisCurveIsFlatLeg` value.
    const auto& flatDiscCurve = thisCurveIsFlatLeg ? discountCurve_[index] : otherDisc;
    const auto& spreadDiscCurve = thisCurveIsFlatLeg ? otherDisc : discountCurve_[index];
    bool flatDiscCurveGiven = !thisCurveIsFlatLeg || discountCurveGiven_[index];
    bool spreadDiscCurveGiven = thisCurveIsFlatLeg || discountCurveGiven_[index];

    // Variables used in the loop below.
    auto pc = ccbsSegment->pillarChoice();
    bool flatIsDomestic = flatIndex->currency() == fxSpotDomCcy;
    Real fxSpotValue = fxSpotQuote->value();

    for (const auto& quoteId : ccbsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto ccbsQuote = ext::dynamic_pointer_cast<CrossCcyBasisSwapQuote>(marketQuote);
        QL_REQUIRE(ccbsQuote, "Expected market quote (" << marketQuote->name() << ") to be of type xccy basis swap.");

        auto helper = createXccyBasisNonResettingHelper(ccbsQuote, ccbsConvention, fxSpotQuote, fxConvention,
            flatDiscCurve, flatDiscCurveGiven, spreadDiscCurve, spreadDiscCurveGiven, flatIndex, spreadIndex,
            flatIsDomestic, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "XCCY Swap", marketQuote);

        data.cashflowGenerator = [helper, fxSpotForCcy, fxSpotDomCcy, fxSpotValue, fxSpotDate,
            flatIsDomestic, flatDiscCurve, spreadDiscCurve, this]() {

            ext::shared_ptr<YieldTermStructure> domCurve;
            ext::shared_ptr<YieldTermStructure> forCurve;
            auto thisCurve = ext::shared_ptr<YieldTermStructure>(helper->termStructure(), null_deleter());
            if (flatIsDomestic) {
                domCurve = !flatDiscCurve.empty() ? *flatDiscCurve : thisCurve;
                forCurve = !spreadDiscCurve.empty() ? *spreadDiscCurve : thisCurve;
            } else {
                forCurve = !flatDiscCurve.empty() ? *flatDiscCurve : thisCurve;
                domCurve = !spreadDiscCurve.empty() ? *spreadDiscCurve : thisCurve;
            }

            Size domLegIdx = flatIsDomestic ? 1 : 0;
            Size forLegIdx = flatIsDomestic ? 0 : 1;

            vector<Leg> legs{ helper->swap()->leg(forLegIdx), helper->swap()->leg(domLegIdx) };
            vector<bool> isPayer{ false, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = fxSpotDomCcy.code();
            vector<string> currencies{ fxSpotForCcy.code(), baseCcy};
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ forCurve, domCurve };
            Real fxRate = fxSpotValue * domCurve->discount(fxSpotDate) / forCurve->discount(fxSpotDate);
            vector<Real> fxRates{ fxRate, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addCrossCcyResettingBasisSwaps(const Size index,
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccbsSegment,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& ccbsConvention,
    const FxSpotInfo& fxSpotInfo,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Date& fxSpotDate,
    bool thisCurveIsFlatLeg,
    const ext::shared_ptr<IborIndex>& thisIndex,
    const Handle<YieldTermStructure>& otherDisc,
    const ext::shared_ptr<IborIndex>& otherIndex,
    vector<RateHelperData>& instruments) {

    // The convention when setting up the cross currency resetting basis swap helper is to call the resetting leg the 
    // "domestic leg" and the constant notional leg the "foreign leg".
    bool resetsOnFlatLeg = ccbsConvention->flatIndexIsResettable();

    // Arrange the domestic and foreign indices for use in the helper based on `resetsOnFlatLeg` value.
    const auto& flatIndex = thisCurveIsFlatLeg ? thisIndex : otherIndex;
    const auto& spreadIndex = thisCurveIsFlatLeg ? otherIndex : thisIndex;
    const auto& domIndex = resetsOnFlatLeg ? flatIndex : spreadIndex;
    const auto& forIndex = resetsOnFlatLeg ? spreadIndex : flatIndex;

    // Arrange the domestic and foreign discount curves for use in the helper based on `resetsOnFlatLeg` value.
    const auto& flatDiscCurve = thisCurveIsFlatLeg ? discountCurve_[index] : otherDisc;
    const auto& spreadDiscCurve = thisCurveIsFlatLeg ? otherDisc : discountCurve_[index];
    bool flatDiscCurveGiven = !thisCurveIsFlatLeg || discountCurveGiven_[index];
    bool spreadDiscCurveGiven = thisCurveIsFlatLeg || discountCurveGiven_[index];

    const auto& domDiscCurve = resetsOnFlatLeg ? flatDiscCurve : spreadDiscCurve;
    const auto& forDiscCurve = resetsOnFlatLeg ? spreadDiscCurve : flatDiscCurve;
    bool domDiscCurveGiven = resetsOnFlatLeg ? flatDiscCurveGiven : spreadDiscCurveGiven;
    bool forDiscCurveGiven = resetsOnFlatLeg ? spreadDiscCurveGiven : flatDiscCurveGiven;

    // Domestic and foreign tenors i.e. the Ibor / ON index tenor on the "domestic" and "foreign" leg for the helper.
    const Period& domTenor = resetsOnFlatLeg ? ccbsConvention->flatTenor() : ccbsConvention->spreadTenor();
    const Period& forTenor = resetsOnFlatLeg ? ccbsConvention->spreadTenor() : ccbsConvention->flatTenor();

    // Invert the given FX spot quote if definition of "domestic" and "foreign" for the helper does not align.
    Handle<Quote> finalFxSpotQuote = fxSpotInfo.quote;
    if (forIndex->currency().code() != fxSpotInfo.pair.first)
        finalFxSpotQuote = Handle<Quote>(makeDerivedQuotePtr(finalFxSpotQuote, [](Real x) { return 1.0 / x; }));

    // Variables used in the loop below.
    auto pc = ccbsSegment->pillarChoice();
    Real fxSpotValue = finalFxSpotQuote->value();
    const string& domCcyCode = domIndex->currency().code();
    const string& forCcyCode = forIndex->currency().code();

    for (const auto& quoteId : ccbsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto ccbsQuote = ext::dynamic_pointer_cast<CrossCcyBasisSwapQuote>(marketQuote);
        QL_REQUIRE(ccbsQuote, "Expected market quote (" << marketQuote->name() << ") to be of type xccy basis swap.");

        auto helper = createXccyBasisResettingHelper(ccbsQuote, ccbsConvention, finalFxSpotQuote, fxConvention,
            domDiscCurve, domDiscCurveGiven, forDiscCurve, forDiscCurveGiven, domIndex, forIndex, domTenor, forTenor,
            resetsOnFlatLeg, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "XCCY Resettable Swap", marketQuote);

        data.cashflowGenerator = [helper, domDiscCurve, forDiscCurve, domCcyCode, forCcyCode, fxSpotValue,
            fxSpotDate, this]() {

            auto thisCurve = ext::shared_ptr<YieldTermStructure>(helper->termStructure(), null_deleter());
            const auto& domCurve = !domDiscCurve.empty() ? *domDiscCurve : thisCurve;
            const auto& forCurve = !forDiscCurve.empty() ? *forDiscCurve : thisCurve;

            auto swap = helper->swap();
            vector<Leg> legs{ swap->leg(0), swap->leg(1), swap->leg(2)};
            vector<bool> isPayer{ false, true, true };
            vector<Real> multipliers{ 1.0E6, 1.0E6, 1.0E6 };
            const string& baseCcy = domCcyCode;
            vector<string> currencies{ forCcyCode, domCcyCode, domCcyCode };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ forCurve, domCurve, domCurve };
            Real fxRate = fxSpotValue * domCurve->discount(fxSpotDate) / forCurve->discount(fxSpotDate);
            vector<Real> fxRates{ fxRate, 1.0, 1.0 };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addCrossCcyFixFloatSwaps(const size_t index, const ext::shared_ptr<YieldCurveSegment>& segment,
    vector<RateHelperData>& instruments) {

    // Note: this curve's yield curve is being determined via that fixed leg of the cross currency fix vs. float swap.
    // The floating leg is in a different currency and it is assumed that the discount and projection curves for that
    // leg are already known and available.
    const Currency& fixedCcy = currency_[index];

    const auto& conventions = InstrumentConventions::instance().conventions();
    auto ccffsConvention = conventions->get<CrossCcyFixFloatSwapConvention>(segment->conventionsID());
    QL_REQUIRE(ccffsConvention->fixedCurrency() == fixedCcy, "YieldCurve: the yield curve currency ("
        << fixedCcy << ") must equal the cross currency fix float swap's fixed leg currency ("
        << ccffsConvention->fixedCurrency() << ") for curve " << curveConfig_[index]->curveID());

    auto ccffsSegment = ext::dynamic_pointer_cast<CrossCcyYieldCurveSegment>(segment);
    QL_REQUIRE(ccffsSegment, "YieldCurve: expected a 'CrossCcyYieldCurveSegment' while "
        "processing cross currency fix vs. float swaps for curve " << curveConfig_[index]->curveID());

    // Floating leg index and currency.
    auto floatIndex = ccffsConvention->index();
    // Note: cannot take by const reference here because floatIndex is potentially cloned below in getIndexWithTs and 
    //       then floatCcy is unusable after that. We use if after that so take it by value.
    Currency floatCcy = floatIndex->currency();

    if (!ccffsConvention->floatTenor() && ext::dynamic_pointer_cast<OvernightIndex>(floatIndex)) {
        WLOG("For curve spec " << curveSpec_[index]->name() << ", the cross currency fix float swaps have an "
            "overnight index on the float leg but no float tenor is provided in the conventions.");
    }

    // Discount curve on the floating leg.
    auto floatDisc = getDiscountCurve(index, ccffsSegment->foreignDiscountCurveID(), floatCcy);

    // Need to retrieve the projection curve for the floating leg.
    // If its ID is empty, set it equal to the floating leg currency discount curve.
    floatIndex = getIndexWithTs(index, floatIndex, ccffsSegment->foreignProjectionCurveID(), floatDisc);

    // Create the FX spot quote for the helper. The quote needs to be number of units of fixed leg currency for 1 unit 
    // of float leg currency. We convert the market quote here if needed.
    auto fxSpotMarketDatum = getFxSpotQuote(ccffsSegment->spotRateID(), asofDate_, loader_, fxTriangulation_);

    // Create a RelinkableHandle from the spot quote.
    FxSpotInfo fxSpotInfo = getFxSpotInfo(index, fxSpotMarketDatum);
    const auto& [fxSpotForCcyStr, fxSpotDomCcyStr] = fxSpotInfo.pair;

    bool floatIsFor = fxSpotForCcyStr == floatCcy.code() && fxSpotDomCcyStr == fixedCcy.code();
    QL_REQUIRE(floatIsFor || (fxSpotForCcyStr == fixedCcy.code() && fxSpotDomCcyStr == floatCcy.code()),
        "The FX spot market quote " << fxSpotForCcyStr << "/" << fxSpotDomCcyStr << " cannot be used in the "
        "building of the curve " << curveSpec_[index]->name() << ".");

    Handle<Quote> fxSpotQuote = fxSpotInfo.quote;
    if (!floatIsFor)
        fxSpotQuote = Handle<Quote>(makeDerivedQuotePtr(fxSpotInfo.quote, [](Real x) { return 1.0 / x; }));

    // Get the FX convention and spot date
    auto fxConvention = getFxConvention(floatCcy.code() + fixedCcy.code());
    Date fxSpotDate = spotDate(*fxConvention, asofDate_);

    if (ccffsConvention->isResettable()) {
        addCrossCcyResettingFixFloatSwaps(index, ccffsSegment, ccffsConvention, fxSpotQuote, fxConvention,
            fixedCcy, floatCcy, fxSpotDate, floatDisc, floatIndex, instruments);
    } else {
        addCrossCcyNonResettingFixFloatSwaps(index, ccffsSegment, ccffsConvention, fxSpotQuote, fxConvention,
            fixedCcy, floatCcy, fxSpotDate, floatDisc, floatIndex, instruments);
    }
}

void YieldCurve::addCrossCcyNonResettingFixFloatSwaps(const Size index,
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention, const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention, const Currency& fxSpotDomCcy, const Currency& fxSpotForCcy,
    const Date& fxSpotDate, const Handle<YieldTermStructure>& floatDisc, const ext::shared_ptr<IborIndex>& floatIndex,
    vector<RateHelperData>& instruments) {

    // Variables used in the loop below.
    auto pc = ccffsSegment->pillarChoice();
    Real fxSpotValue = fxSpotQuote->value();

    for (const auto& quoteId : ccffsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto ccffsQuote = ext::dynamic_pointer_cast<CrossCcyFixFloatSwapQuote>(marketQuote);
        QL_REQUIRE(ccffsQuote, "Expected market quote (" << marketQuote->name() << ") to be xccy fix float swap.");

        auto helper = createXccyFixFloatNonResettingHelper(ccffsQuote, ccffsConvention, fxSpotQuote, fxConvention,
            currency_[index], floatDisc, floatIndex, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "XCCY Fix-Float Swap", marketQuote);

        data.cashflowGenerator = [helper, fxSpotValue, fxSpotDate, fxSpotDomCcy, fxSpotForCcy, floatDisc, this]() {

            auto domCurve = ext::shared_ptr<YieldTermStructure>(helper->termStructure(), null_deleter());
            const auto& forCurve = *floatDisc;

            vector<Leg> legs{ helper->swap()->leg(0), helper->swap()->leg(1) };
            vector<bool> isPayer{ true, false };
            vector<Real> multipliers{ 1.0E6, 1.0E6 };
            const string& baseCcy = fxSpotDomCcy.code();
            vector<string> currencies{ baseCcy, fxSpotForCcy.code() };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ domCurve, forCurve };
            Real fxRate = fxSpotValue * domCurve->discount(fxSpotDate) / forCurve->discount(fxSpotDate);
            vector<Real> fxRates{ 1.0, fxRate };

            return getCashflowReportData(legs, isPayer, multipliers, baseCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

void YieldCurve::addCrossCcyResettingFixFloatSwaps(const Size index,
    const ext::shared_ptr<CrossCcyYieldCurveSegment>& ccffsSegment,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& ccffsConvention, const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention, const Currency& fxSpotDomCcy, const Currency& fxSpotForCcy,
    const Date& fxSpotDate, const Handle<YieldTermStructure>& floatDisc, const ext::shared_ptr<IborIndex>& floatIndex,
    vector<RateHelperData>& instruments) {

    // Variables used in the loop below.
    auto pc = ccffsSegment->pillarChoice();
    Real fxSpotValue = fxSpotQuote->value();
    bool resetsOnFloatLeg = ccffsConvention->floatIndexIsResettable();

    for (const auto& quoteId : ccffsSegment->quotes()) {

        ext::shared_ptr<MarketDatum> marketQuote = loader_.get(quoteId, asofDate_);
        if (!marketQuote)
            continue;

        auto ccffsQuote = ext::dynamic_pointer_cast<CrossCcyFixFloatSwapQuote>(marketQuote);
        QL_REQUIRE(ccffsQuote, "Expected market quote (" << marketQuote->name() << ") to be xccy fix float swap.");

        auto helper = createXccyFixFloatResettingHelper(ccffsQuote, ccffsConvention, fxSpotQuote, fxConvention,
            currency_[index], floatDisc, floatIndex, resetsOnFloatLeg, pc);

        // Create the RateHelperData instance to be added to the instruments vector.
        auto data = makeRateHelperData(helper, pc, "XCCY Fix-Float Resettable Swap", marketQuote);

        data.cashflowGenerator = [helper, fxSpotValue, fxSpotDate, fxSpotDomCcy, fxSpotForCcy,
            floatDisc, resetsOnFloatLeg, this]() {

            auto domCurve = ext::shared_ptr<YieldTermStructure>(helper->termStructure(), null_deleter());
            const auto& forCurve = *floatDisc;
            Real fxRate = fxSpotValue * domCurve->discount(fxSpotDate) / forCurve->discount(fxSpotDate);

            const string& domCcy = fxSpotDomCcy.code();
            const string& forCcy = fxSpotForCcy.code();
            const auto& resetCcy = resetsOnFloatLeg ? forCcy : domCcy;
            const auto& resetCurve = resetsOnFloatLeg ? forCurve : domCurve;
            const auto& resetFx = resetsOnFloatLeg ? fxRate : 1.0;

            vector<Leg> legs{ helper->swap()->leg(0), helper->swap()->leg(1), helper->swap()->leg(2) };
            vector<bool> isPayer{ true, false, resetsOnFloatLeg };
            vector<Real> multipliers{ 1.0E6, 1.0E6, 1.0E6 };
            vector<string> currencies{ forCcy, domCcy, resetCcy };
            vector<ext::shared_ptr<YieldTermStructure>> discountCurves{ forCurve, domCurve, resetCurve };
            vector<Real> fxRates{ fxRate, 1.0, resetFx };

            return getCashflowReportData(legs, isPayer, multipliers, domCcy, currencies, asofDate_,
                discountCurves, fxRates, {}, {});
        };

        // Add the rate helper data to the instruments vector.
        instruments.push_back(std::move(data));
    }
}

const Handle<YieldTermStructure>& YieldCurve::handle(const std::string& specName) const { return h_[index(specName)]; }

const Handle<YieldTermStructure>& YieldCurve::flattenedHandle(const string& specName) const {

    // If preserveQuoteLinkage_ is false, just return the original handle as it is flattened already.
    if (!preserveQuoteLinkage_)
        return handle(specName);

    // If the `specName` is bootstrapped, return the flattened yield term structure handle for it.
    auto curveIndex = index(specName);
    if (bootstrappedCurveIndices_.contains(curveIndex)) {
        auto it = flattenedYtshs_.find(curveIndex);
        QL_REQUIRE(it != flattenedYtshs_.end(), "YieldCurve: spec name " << specName << " is for a bootstrapped "
            "term structure but no flattened yield term structure is available for it.");
        return it->second;
    }

    // If the `specName` is not bootstrapped, just return the usual handle.
    return handle(specName);
}

QuantLib::ext::shared_ptr<YieldCurveCalibrationInfo> YieldCurve::calibrationInfo(const std::string& specName) const {
    return calibrationInfo_[index(specName)];
}

const std::vector<YieldCurve::NodeInfo>& YieldCurve::nodeInfo(const string& specName) const {
    return nodeInfo_[index(specName)];
}

const map<YieldCurve::FxPair, RelinkableHandle<Quote>>& YieldCurve::fxSpotInfo(const string& specName) const {
    return fxSpotInfo_[index(specName)];
}

std::size_t YieldCurve::index(const std::string& specName) const {
    if (curveSpec_.size() == 1 && specName.empty())
        return 0;
    auto i =
        std::find_if(curveSpec_.begin(), curveSpec_.end(),
                     [&specName](const QuantLib::ext::shared_ptr<YieldCurveSpec>& s) { return s->name() == specName; });
    QL_REQUIRE(i != curveSpec_.end(), "YieldCurve::index(" << specName << "): spec name not found.");
    return std::distance(curveSpec_.begin(), i);
}

bool YieldCurve::isThisCurve(QuantLib::Size index, const std::string& projCurveId) const {
    return projCurveId.empty() || projCurveId == curveConfig_[index]->curveID();
}

const Handle<YieldTermStructure>& YieldCurve::projCurveTs(const Currency& projCurveCcy,
    const string& projCurveId, const string& curveSpecBeingBuilt) const {

    string projCurveSpec = yieldCurveKey(projCurveCcy, projCurveId);
    auto it = requiredYieldCurveHandles_.find(projCurveSpec);
    QL_REQUIRE(it != requiredYieldCurveHandles_.end(), "YieldCurve: the projection curve, " << projCurveSpec <<
        ", required in the building of the curve, " << curveSpecBeingBuilt << ", was not found.");
    return it->second;
}

pair<ext::shared_ptr<IborIndex>, bool> YieldCurve::getIndexWithTs(Size index,
    const ext::shared_ptr<IborIndex>& iborIndex, const string& projCurveId) const {

    if (isThisCurve(index, projCurveId))
        return {iborIndex, false};

    return {iborIndex->clone(projCurveTs(iborIndex->currency(), projCurveId, curveSpec_[index]->name())), true};
}

pair<ext::shared_ptr<OvernightIndex>, bool> YieldCurve::getIndexWithTs(Size index,
    const ext::shared_ptr<OvernightIndex>& onIndex, const string& projCurveId) const {

    if (isThisCurve(index, projCurveId))
        return {onIndex, false};

    string curveSpecBeingBuilt = curveSpec_[index]->name();
    const auto& projCurveYtsh = projCurveTs(onIndex->currency(), projCurveId, curveSpecBeingBuilt);
    auto cloned = ext::dynamic_pointer_cast<OvernightIndex>(onIndex->clone(projCurveYtsh));
    QL_REQUIRE(cloned, "YieldCurve: expected the cloned index for the projection curve, " << projCurveId <<
        ", required in the building of the curve, " << curveSpecBeingBuilt << ", to be an overnight index.");
    return {cloned, true};
}

ext::shared_ptr<IborIndex> YieldCurve::getIndexWithTs(Size index, const ext::shared_ptr<IborIndex>& iborIndex,
    const std::string& projCurveId, const Handle<YieldTermStructure>& discYtsh) const {

    if (projCurveId.empty())
        return iborIndex->clone(discYtsh);

    return iborIndex->clone(projCurveTs(iborIndex->currency(), projCurveId, curveSpec_[index]->name()));
}

Handle<YieldTermStructure> YieldCurve::getDiscountCurve(Size index, const string& discCurveId,
    const Currency& discCurveCcy) const {

    if (!discCurveId.empty()) {
        auto it = requiredYieldCurveHandles_.find(yieldCurveKey(discCurveCcy, discCurveId));
        QL_REQUIRE(it != requiredYieldCurveHandles_.end(), "The discount curve, " << discCurveId
            << ", required in the building of the curve, " << curveSpec_[index]->name() << ", was not found.");
        return it->second;
    }

    QL_REQUIRE(market_, "YieldCurve: while building curve " << curveSpec_[index]->name() << " an attempt is being "
        "made to look up the discount curve for currency " << discCurveCcy.code() << " but there is no market. "
        "Provide the explicit discount curve ID in the curve configuration.");

    // Fall back on the discount curve in the discount curve currency if no discount curve ID given.
    // Look up the `inccy` configuration discount curve. It falls back to `default` if no `inccy`.
    DLOG("YieldCurve: no discount curve provided for building curve " << curveSpec_[index]->name()
        << ", looking up the inccy curve in the market.");
    return market_->discountCurve(discCurveCcy.code(), Market::inCcyConfiguration);
}

YieldCurve::RateHelperData YieldCurve::makeRateHelperData(const ext::shared_ptr<RateHelper>& helper,
    YieldCurveSegment::PillarChoice pc, const std::string& instrumentType,
    const ext::shared_ptr<MarketDatum>& marketQuote, Real qeScaling) {

    RateHelperData data{
        helper,
        mainPillarDate(pc, helper->pillarDate()),
        additionalPillarDates(pc, helper->earliestDate()),
        instrumentType,
        marketQuote->name(),
        marketQuote->quote()->value()
    };

    if (preserveQuoteLinkage_)
        data.marketDatum = marketQuote;

    data.quoteErrorGenerator = [helper, qeScaling]() {
        return qeScaling * helper->quoteError();
    };

    return data;
}

void YieldCurve::populateNodeInfo(Size index, const vector<RateHelperData>& rateHelperData) {

    // In future, we may want a separate flag for finer control over whether to populate node information or not.
    if (!preserveQuoteLinkage_)
        return;

    vector<NodeInfo> tmpNodes;
    tmpNodes.reserve(rateHelperData.size());

    for (const auto& rhd : rateHelperData) {

        if (rhd.mainPillarDate == Date()) {
            WLOG("YieldCurve: expected non-empty main pillar date when populating node information for "
                << curveSpec_[index]->name() << " on date " << io::iso_date(asofDate_));
            return;
        }

        if (!rhd.marketDatum) {
            WLOG("YieldCurve: expected non-null market data quote when when populating node information for "
                << curveSpec_[index]->name() << " on date " << io::iso_date(asofDate_));
            return;
        }

        Time pillarTime = p_[index]->timeFromReference(rhd.mainPillarDate);
        tmpNodes.emplace_back(pillarTime, rhd.marketDatum);
    }

    // Make sure `tmpNodes` are sorted by `mainPillarTime`.
    std::sort(tmpNodes.begin(), tmpNodes.end(), [](const NodeInfo& a, const NodeInfo& b) {
        return a.mainPillarTime < b.mainPillarTime; });

    // Populate the main `nodeInfo_` container.
    nodeInfo_[index] = std::move(tmpNodes);
}

YieldCurve::FxSpotInfo YieldCurve::getFxSpotInfo(Size index, const ext::shared_ptr<FXSpotQuote>& fxSpotQuote) {
    FxPair key{ fxSpotQuote->unitCcy(), fxSpotQuote->ccy() };

    auto [it, _] = fxSpotInfo_[index].try_emplace(std::move(key),
        RelinkableHandle<Quote>(fxSpotQuote->quote().currentLink()));

    return { it->first, it->second };
}

YieldCurve::ExtrapolationMethod parseYieldCurveExtrapolationMethod(const std::string& s) {
    if (s == "ContinuousForward")
        return YieldCurve::ExtrapolationMethod::ContinuousForward;
    else if (s == "DiscreteForward")
        return YieldCurve::ExtrapolationMethod::DiscreteForward;
    else {
        QL_FAIL("YieldCurve::ExtrapolationMethod '" << s
                                                  << "' not recognized, expected ContinuousForward, DiscreteForward");
    }
}

std::ostream& operator<<(std::ostream& os, const YieldCurve::ExtrapolationMethod c) {
    if (c == YieldCurve::ExtrapolationMethod::ContinuousForward) {
        return os << "ContinuousForward";
    } else if (c == YieldCurve::ExtrapolationMethod::DiscreteForward) {
        return os << "DiscreteForward";
    } else {
        QL_FAIL("Unknonw YieldCurve::ExtrapolationMethod value " << static_cast<std::size_t>(c));
    }
}

ext::shared_ptr<DepositRateHelper> createDepositHelper(const ext::shared_ptr<MoneyMarketQuote>& quote,
    const ext::shared_ptr<DepositConvention>& convention, YieldCurveSegment::PillarChoice pc) {

    Period depositTerm = quote->term();
    Period fwdStart = quote->fwdStart();
    QL_REQUIRE(fwdStart.units() == Days, "The forward start time unit for deposits must be expressed in days.");
    Natural fwdStartDays = static_cast<Natural>(fwdStart.length());
    Handle<Quote> hQuote(quote->quote());

    if (convention->indexBased()) {
        // indexName will have the form ccy-name so examples would be: EUR-EONIA, USD-FedFunds, EUR-EURIBOR, etc.
        string indexName = convention->index();
        ext::shared_ptr<IborIndex> index;
        if (isOvernightIndex(indexName)) {
            // No need for the term here
            index = parseIborIndex(indexName);
        } else {
            // Note that a depositTerm with units Days here could end up as a string with another unit
            // For example:
            // 7 * Days will go to ccy-tenor-1W - CNY IR index is a case
            // 28 * Days will go to ccy-tenor-4W - MXN TIIE is a case
            // parseIborIndex should be able to handle this for appropriate depositTerm values
            stringstream ss;
            ss << indexName << "-" << io::short_period(depositTerm);
            indexName = ss.str();
            index = parseIborIndex(indexName);
        }
        return ext::make_shared<DepositRateHelper>(
            hQuote, depositTerm, fwdStartDays, index->fixingCalendar(), index->businessDayConvention(),
            index->endOfMonth(), index->dayCounter(), pillarChoice(pc));
    } else {
        return ext::make_shared<DepositRateHelper>(
            hQuote, depositTerm, fwdStartDays, convention->calendar(), convention->convention(),
            convention->eom(), convention->dayCounter(), pillarChoice(pc));
    }
}

ext::shared_ptr<FraRateHelper> createFraHelper(const ext::shared_ptr<MarketDatum>& quote,
    const ext::shared_ptr<FraConvention>& convention, YieldCurveSegment::PillarChoice pc) {

    if (auto immFraQuote = ext::dynamic_pointer_cast<ImmFraQuote>(quote)) {
        auto immOffsetStart = static_cast<Natural>(immFraQuote->imm1());
        auto immOffsetEnd = static_cast<Natural>(immFraQuote->imm2());
        return ext::make_shared<FraRateHelper>(immFraQuote->quote(), immOffsetStart, immOffsetEnd, convention->index(),
            pillarChoice(pc), Date(), true, convention->endDateFromStart());
    }

    if (auto fraQuote = ext::dynamic_pointer_cast<FRAQuote>(quote)) {
        Period periodToStart = fraQuote->fwdStart();
        return ext::make_shared<FraRateHelper>(fraQuote->quote(), periodToStart, convention->index(),
            pillarChoice(pc), Date(), true, convention->endDateFromStart());
    }

    QL_FAIL("Market quote '" << quote->name() << "' was not of type 'ImmFraQuote' or 'FRAQuote'.");
}

ext::shared_ptr<OvernightIndexFutureRateHelper> createOiFutureHelper(const Date& asof,
    const ext::shared_ptr<OIFutureQuote>& quote, const Handle<Quote>& convexityQuote,
    const ext::shared_ptr<FutureConvention>& convention, const ext::shared_ptr<OvernightIndex>& onIndex,
    YieldCurveSegment::PillarChoice pc) {

    // Check that the tenor of the quote is expressed in months or years.
    // Otherwise, the date calculations below do not make sense.
    const Period& qTenor = quote->tenor();
    auto qTenorUnits = qTenor.units();
    QL_REQUIRE(qTenorUnits == Months || qTenorUnits == Years, "Tenor of overnight indexed future quote ("
        << quote->name() << ") must be expressed in months or years");

    auto tenorInConv = convention->overnightIndexTenor();
    QL_REQUIRE(!tenorInConv || *tenorInConv == qTenor, "Overnight index tenor in future convention for index "
        << onIndex->name() << " must match the tenor of the future quote (" << quote->name() << ")");

    auto [contractMonth, contractYear] = getMonthYear(normaliseDeliveryCode(quote->contractMonth()));
    auto [startDate, endDate] = getOiFutureStartEndDate(contractMonth, contractYear, qTenor,
        convention->dateGenerationRule(), convention->calendar());

    if (endDate <= asof) {
        DLOG("Skipping the overnight index future quote " << quote->name() << " because its "
            << "end date, " << io::iso_date(endDate) << ", is not greater than the valuation date, "
            << io::iso_date(asof) << ".");
        return nullptr;
    }

    return ext::make_shared<OvernightIndexFutureRateHelper>(quote->quote(), startDate, endDate, onIndex,
        convexityQuote, convention->overnightIndexFutureNettingType(), pillarChoice(pc));
}

ext::shared_ptr<FuturesRateHelper> createMmFutureHelper(const Date& asof, const ext::shared_ptr<MMFutureQuote>& quote,
    const Handle<Quote>& convexityQuote, const ext::shared_ptr<FutureConvention>& convention,
    YieldCurveSegment::PillarChoice pc) {

    // Validate the date generation rule.
    using FCDGR = FutureConvention::DateGenerationRule;
    auto dgr = convention->dateGenerationRule();
    QL_REQUIRE(dgr == FCDGR::IMM || dgr == FCDGR::IMMEUR || dgr == FCDGR::IMMAUD || dgr == FCDGR::IMMNZD
        || dgr == FCDGR::IMMCAD, "For MM Futures only 'IMM', 'IMMEUR', 'IMMAUD', 'IMMNZD', or 'IMMCAD' are allowed "
        "as date generation rules, check the future convention '" << convention->id() << "'");

    auto [expiryMonth, expiryYear] = getMonthYear(normaliseDeliveryCode(quote->expiry()));
    Date expiryDate = getMmFutureExpiryDate(expiryMonth, expiryYear, dgr);

    if (expiryDate < asof) {
        DLOG("Skipping the money market future quote " << quote->name() << " because its expiry date, "
            << io::iso_date(expiryDate) << ", is less than the valuation date, " << io::iso_date(asof) << ".");
        return nullptr;
    }

    // Determine helper end date.
    auto futureIndex = convention->index();
    Date helperEndDate = getMmFutureEndDate(futureIndex, expiryDate, expiryMonth, expiryYear,
        convention->mmFutureRateHelperEndDate(), dgr);

    // Determine custom pillar date, if configured.
    Date customPillarDate;
    bool allowCustomPillarAfterLatestRelevantDate = false;
    bool useCustomPillar = usesMmFuturePillarDate(pc);
    auto effPillarChoice = pillarChoice(pc);
    if (useCustomPillar) {
        auto mmfpdType = convention->mmFuturePillarDate();
        customPillarDate = getMmFutureEndDate(futureIndex, expiryDate, expiryMonth, expiryYear, mmfpdType, dgr);
        effPillarChoice = Pillar::Choice::CustomDate;
        allowCustomPillarAfterLatestRelevantDate = customPillarDate > helperEndDate;
    }

    if (convention->mmFutureRateHelperEndDate() == FutureConvention::MmFutureDate::IndexMaturity) {
        Futures::Type futuresType = dgr == FCDGR::IMM ? Futures::IMM : Futures::Custom;
        return ext::make_shared<FuturesRateHelper>(quote->quote(), expiryDate, futureIndex, convexityQuote, futuresType,
            effPillarChoice, customPillarDate, allowCustomPillarAfterLatestRelevantDate);
    } else {
        return ext::make_shared<FuturesRateHelper>(quote->quote(), expiryDate, helperEndDate, futureIndex->dayCounter(),
            convexityQuote, Futures::Custom, effPillarChoice, customPillarDate,
            allowCustomPillarAfterLatestRelevantDate);
    }
}

ext::shared_ptr<BRLCdiRateHelper> createBrlCdiHelper(const ext::shared_ptr<SwapQuote>& quote,
    const ext::shared_ptr<OisConvention>& convention, const ext::shared_ptr<BRLCdi>& brlCdiIndex,
    bool brlCdiIndexTsGiven, const Handle<YieldTermStructure>& discountCurve, bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc) {

    bool telescopicDates = true;

    return ext::make_shared<BRLCdiRateHelper>(quote->term(), quote->quote(), brlCdiIndex, brlCdiIndexTsGiven,
        discountCurve, discountTsGiven, telescopicDates, pillarChoice(pc));
}

ext::shared_ptr<QuantExt::OISRateHelper> createOisHelper(const ext::shared_ptr<SwapQuote>& quote,
    const ext::shared_ptr<OisConvention>& convention, const ext::shared_ptr<OvernightIndex>& onIndex,
    bool onIndexTsGiven, const Handle<YieldTermStructure>& discountCurve, bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc) {

    bool telescopicDates = true;

    return ext::make_shared<QuantExt::OISRateHelper>(convention->spotLag(), quote->term(), quote->quote(), onIndex,
        onIndexTsGiven, convention->fixedDayCounter(), convention->fixedCalendar(), convention->paymentLag(),
        convention->eom(), convention->fixedFrequency(), convention->fixedConvention(),
        convention->fixedPaymentConvention(), convention->rule(), discountCurve, discountTsGiven, telescopicDates,
        pillarChoice(pc), Date(), convention->paymentCalendar(), convention->rateCutoff());
}

ext::shared_ptr<QuantExt::DatedOISRateHelper> createDatedOisHelper(const ext::shared_ptr<SwapQuote>& quote,
    const ext::shared_ptr<OisConvention>& convention, const ext::shared_ptr<OvernightIndex>& onIndex,
    bool onIndexTsGiven, const Handle<YieldTermStructure>& discountCurve, bool discountTsGiven,
    YieldCurveSegment::PillarChoice pc) {

    bool telescopicDates = true;

    return ext::make_shared<QuantExt::DatedOISRateHelper>(quote->startDate(), quote->maturityDate(), quote->quote(),
        onIndex, onIndexTsGiven, convention->fixedDayCounter(), convention->fixedCalendar(), convention->paymentLag(),
        convention->fixedFrequency(), convention->fixedConvention(), convention->fixedPaymentConvention(),
        convention->rule(), discountCurve, discountTsGiven, telescopicDates, pillarChoice(pc), Date(),
        convention->paymentCalendar(), convention->rateCutoff());
}

ext::shared_ptr<QuantExt::AverageOISRateHelper> createAverageOisHelper(const ext::shared_ptr<SwapQuote>& swapQuote,
    const ext::shared_ptr<BasisSwapQuote>& spreadQuote, const ext::shared_ptr<AverageOisConvention>& convention,
    const ext::shared_ptr<OvernightIndex>& onIndex, bool onIndexTsGiven,
    const Handle<YieldTermStructure>& discountCurve, bool discountTsGiven, YieldCurveSegment::PillarChoice pc) {

    const Period& tenor = swapQuote->term();
    QL_REQUIRE(tenor == spreadQuote->maturity(), "The swap quote tenor (" << tenor << ") and basis spread quote tenor ("
        << spreadQuote->maturity() << ") of the average OIS quote should be the same.");

    bool telescopicDates = true;

    return ext::make_shared<AverageOISRateHelper>(swapQuote->quote(), convention->spotLag() * Days, tenor,
        convention->fixedTenor(), convention->fixedDayCounter(), convention->fixedCalendar(),
        convention->fixedConvention(), convention->fixedPaymentConvention(), onIndex, onIndexTsGiven,
        convention->onTenor(), spreadQuote->quote(), convention->rateCutoff(), discountCurve, discountTsGiven,
        telescopicDates, pillarChoice(pc));
}

ext::shared_ptr<QuantExt::SubPeriodsSwapHelper> createSubPeriodsSwapHelper(const ext::shared_ptr<SwapQuote>& quote,
    const ext::shared_ptr<IRSwapConvention>& convention, const Handle<YieldTermStructure>& discountCurve,
    YieldCurveSegment::PillarChoice pc) {

    return ext::make_shared<SubPeriodsSwapHelper>(quote->quote(), quote->term(), Period(convention->fixedFrequency()),
        convention->fixedCalendar(), convention->fixedDayCounter(), convention->fixedConvention(),
        Period(convention->floatFrequency()), convention->index(), convention->index()->dayCounter(), discountCurve,
        convention->subPeriodsCouponType(), pillarChoice(pc));
}

ext::shared_ptr<SwapRateHelper> createSwapHelper(const ext::shared_ptr<SwapQuote>& quote,
    const ext::shared_ptr<IRSwapConvention>& convention, const Handle<YieldTermStructure>& discountCurve,
    YieldCurveSegment::PillarChoice pc) {

    return ext::make_shared<SwapRateHelper>(quote->quote(), quote->term(), convention->fixedCalendar(),
        convention->fixedFrequency(), convention->fixedConvention(), convention->fixedDayCounter(), convention->index(),
        Handle<Quote>(), 0 * Days, discountCurve, Null<Natural>(), pillarChoice(pc));
}

ext::shared_ptr<TenorBasisSwapHelper> createTenorBasisSwapHelper(const ext::shared_ptr<BasisSwapQuote>& quote,
    const ext::shared_ptr<TenorBasisSwapConvention>& convention, const Handle<YieldTermStructure>& discountCurve,
    bool discountTsGiven, const ext::shared_ptr<IborIndex>& payIndex, bool payIndexTsGiven,
    const ext::shared_ptr<IborIndex>& receiveIndex, bool receiveIndexTsGiven, YieldCurveSegment::PillarChoice pc) {

    bool telescopicDates = true;

    return ext::make_shared<TenorBasisSwapHelper>(quote->quote(), quote->maturity(), payIndex, receiveIndex,
        discountCurve, payIndexTsGiven, receiveIndexTsGiven, discountTsGiven, convention->spreadOnRec(),
        convention->includeSpread(), convention->payFrequency(), convention->receiveFrequency(), telescopicDates,
        convention->subPeriodsCouponType(), pillarChoice(pc), Date(), convention->isPayAveraged(),
        convention->isRecAveraged());
}

ext::shared_ptr<BasisTwoSwapHelper> createBasisTwoSwapHelper(const ext::shared_ptr<BasisSwapQuote>& quote,
    const ext::shared_ptr<TenorBasisTwoSwapConvention>& convention, const Handle<YieldTermStructure>& discountCurve,
    bool discountTsGiven, const ext::shared_ptr<IborIndex>& shortIndex, bool shortIndexTsGiven,
    const ext::shared_ptr<IborIndex>& longIndex, bool longIndexTsGiven, YieldCurveSegment::PillarChoice pc) {

    return ext::make_shared<BasisTwoSwapHelper>(quote->quote(), quote->maturity(), convention->calendar(),
        convention->longFixedFrequency(), convention->longFixedConvention(), convention->longFixedDayCounter(),
        longIndex, longIndexTsGiven, convention->shortFixedFrequency(), convention->shortFixedConvention(),
        convention->shortFixedDayCounter(), shortIndex, convention->longMinusShort(), shortIndexTsGiven, discountCurve,
        discountTsGiven, pillarChoice(pc));
}

ext::shared_ptr<BMASwapRateHelper> createBmaSwapHelper(const ext::shared_ptr<BMASwapQuote>& quote,
    const ext::shared_ptr<BMABasisSwapConvention>& convention, const Handle<YieldTermStructure>& discountCurve,
    const ext::shared_ptr<BMAIndexWrapper>& bmaIndex, const ext::shared_ptr<IborIndex>& iborIndex,
    YieldCurveSegment::PillarChoice pc) {

    return ext::make_shared<BMASwapRateHelper>(quote->quote(), quote->maturity(), convention->bmaSettlementDays(),
        convention->bmaLegCalendar(), quote->term(), bmaIndex->businessDayConvention(), convention->bmaLegDayCounter(),
        bmaIndex->bma(), convention->bmaPaymentCalendar(), convention->bmaPaymentConvention(),
        convention->bmaPaymentLag(), convention->indexSettlementDays(), convention->indexPaymentPeriod(),
        convention->indexConvention(), iborIndex, convention->indexPaymentCalendar(),
        convention->indexPaymentConvention(), convention->indexPaymentLag(), convention->overnightLockoutDays(),
        discountCurve, pillarChoice(pc));
}

ext::shared_ptr<CrossCcyBasisSwapHelper> createXccyBasisNonResettingHelper(
    const ext::shared_ptr<CrossCcyBasisSwapQuote>& quote,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& convention, const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention, const Handle<YieldTermStructure>& flatDiscCurve,
    bool flatDiscCurveGiven, const Handle<YieldTermStructure>& spreadDiscCurve, bool spreadDiscCurveGiven,
    const ext::shared_ptr<IborIndex>& flatIndex, const ext::shared_ptr<IborIndex>& spreadIndex, bool flatIsDomestic,
    YieldCurveSegment::PillarChoice pc) {

    // Variables used in the ctor below.
    bool flatIndexGiven = true;
    bool spreadIndexGiven = true;
    Real spreadOnFlatLeg = 0.0;
    Real flatGearing = 1.0;
    Real spreadGearing = 1.0;
    Calendar flatCalendar;
    Calendar spreadCalendar;
    bool telescopicDates = true;
    Date customPillarDate;

    // These are not used if FX convention has a settlement convention.
    vector<Natural> fxSpotSettleDays{ fxConvention->spotDays() };
    vector<Calendar> fxSpotSettleCals{ fxConvention->advanceCalendar() };

    return ext::make_shared<CrossCcyBasisSwapHelper>(quote->quote(), fxSpotQuote, convention->settlementDays(),
        convention->settlementCalendar(), quote->maturity(), convention->rollConvention(), flatIndex, spreadIndex,
        flatDiscCurve, spreadDiscCurve, flatIndexGiven, spreadIndexGiven, flatDiscCurveGiven, spreadDiscCurveGiven,
        convention->eom(), flatIsDomestic, convention->flatTenor(), convention->spreadTenor(), spreadOnFlatLeg,
        flatGearing, spreadGearing, flatCalendar, spreadCalendar, fxSpotSettleDays, fxSpotSettleCals,
        convention->paymentLag(), convention->flatPaymentLag(), convention->includeSpread(), convention->lookback(),
        convention->fixingDays(), convention->rateCutoff(), convention->isAveraged(), convention->flatIncludeSpread(),
        convention->flatLookback(), convention->flatFixingDays(), convention->flatRateCutoff(),
        convention->flatIsAveraged(), telescopicDates, pillarChoice(pc), customPillarDate,
        convention->observationShift(), convention->flatObservationShift(), fxConvention->settlementConvention());
}

ext::shared_ptr<CrossCcyBasisMtMResetSwapHelper> createXccyBasisResettingHelper(
    const ext::shared_ptr<CrossCcyBasisSwapQuote>& quote,
    const ext::shared_ptr<CrossCcyBasisSwapConvention>& convention, const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention, const Handle<YieldTermStructure>& domDisc, bool domDiscGiven,
    const Handle<YieldTermStructure>& forDisc, bool forDiscGiven, const ext::shared_ptr<IborIndex>& domIndex,
    const ext::shared_ptr<IborIndex>& forIndex, const Period& domTenor, const Period& forTenor,
    bool spreadOnForeignCcy, YieldCurveSegment::PillarChoice pc) {

    // Variables used in the ctor below.
    bool domIndexTsGiven = true;
    Handle<YieldTermStructure> domFxFwdCurve;
    bool forIndexTsGiven = true;
    Handle<YieldTermStructure> forFxFwdCurve;

    // These are not used if FX convention has a settlement convention.
    vector<Natural> fxSpotSettleDays{ fxConvention->spotDays() };
    vector<Calendar> fxSpotSettleCals{ fxConvention->advanceCalendar() };

    bool telescopicDates = true;
    Date customPillarDate;

    return ext::make_shared<CrossCcyBasisMtMResetSwapHelper>(quote->quote(), fxSpotQuote,
        convention->settlementDays(), convention->settlementCalendar(), quote->maturity(), convention->rollConvention(),
        forIndex, domIndex, forDisc, domDisc, forIndexTsGiven, domIndexTsGiven, forDiscGiven, domDiscGiven,
        forFxFwdCurve, domFxFwdCurve, convention->eom(), spreadOnForeignCcy, forTenor, domTenor, convention->paymentLag(),
        convention->flatPaymentLag(), fxSpotSettleDays, fxSpotSettleCals, convention->includeSpread(),
        convention->lookback(), convention->fixingDays(), convention->rateCutoff(), convention->isAveraged(),
        convention->flatIncludeSpread(), convention->flatLookback(), convention->flatFixingDays(),
        convention->flatRateCutoff(), convention->flatIsAveraged(), telescopicDates, pillarChoice(pc), customPillarDate,
        convention->observationShift(), convention->flatObservationShift(), fxConvention->settlementConvention());
}

ext::shared_ptr<CrossCcyFixFloatSwapHelper> createXccyFixFloatNonResettingHelper(
    const ext::shared_ptr<CrossCcyFixFloatSwapQuote>& quote,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& convention,
    const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Currency& fixedCcy,
    const Handle<YieldTermStructure>& floatDisc,
    const ext::shared_ptr<IborIndex>& floatIndex,
    YieldCurveSegment::PillarChoice pc) {

    // Variables used in the ctor below.
    Handle<Quote> spread;
    bool telescopicDates = true;
    Date customPillarDate;

    // These are not used if FX convention has a settlement convention.
    vector<Natural> fxSpotSettleDays{ fxConvention->spotDays() };
    vector<Calendar> fxSpotSettleCals{ fxConvention->advanceCalendar() };

    return ext::make_shared<CrossCcyFixFloatSwapHelper>(quote->quote(), fxSpotQuote, convention->settlementDays(),
        convention->settlementCalendar(), convention->settlementConvention(), quote->maturity(), fixedCcy,
        convention->fixedFrequency(), convention->fixedConvention(), convention->fixedDayCounter(), floatIndex,
        floatDisc, spread, convention->eom(), telescopicDates, pillarChoice(pc), customPillarDate,
        fxSpotSettleDays, fxSpotSettleCals, convention->includeSpread(), convention->lookback(),
        convention->fixingDays(), convention->rateCutoff(), convention->isAveraged(), convention->observationShift(),
        fxConvention->settlementConvention(), convention->floatTenor(), convention->fixedPaymentLag(),
        convention->floatPaymentLag());
}

ext::shared_ptr<CrossCcyFixFloatMtMResetSwapHelper> createXccyFixFloatResettingHelper(
    const ext::shared_ptr<CrossCcyFixFloatSwapQuote>& quote,
    const ext::shared_ptr<CrossCcyFixFloatSwapConvention>& convention,
    const Handle<Quote>& fxSpotQuote,
    const ext::shared_ptr<FXConvention>& fxConvention,
    const Currency& fixedCcy,
    const Handle<YieldTermStructure>& floatDisc,
    const ext::shared_ptr<IborIndex>& floatIndex,
    bool resetsOnFloatLeg,
    YieldCurveSegment::PillarChoice pc) {

    // Variables used in the ctor below.
    Handle<Quote> spread;
    bool telescopicDates = true;
    Date customPillarDate;

    // These are not used if FX convention has a settlement convention.
    vector<Natural> fxSpotSettleDays{ fxConvention->spotDays() };
    vector<Calendar> fxSpotSettleCals{ fxConvention->advanceCalendar() };

    return ext::make_shared<CrossCcyFixFloatMtMResetSwapHelper>(quote->quote(), fxSpotQuote,
        convention->settlementDays(), convention->settlementCalendar(), convention->settlementConvention(),
        quote->maturity(), fixedCcy, convention->fixedFrequency(), convention->fixedConvention(),
        convention->fixedDayCounter(), floatIndex, floatDisc, spread, convention->eom(), resetsOnFloatLeg,
        telescopicDates, pillarChoice(pc), customPillarDate, fxSpotSettleDays, fxSpotSettleCals,
        convention->includeSpread(), convention->lookback(), convention->fixingDays(),
        convention->rateCutoff(), convention->isAveraged(), convention->observationShift(),
        fxConvention->settlementConvention(), convention->floatTenor(), convention->fixedPaymentLag(),
        convention->floatPaymentLag());
}

ext::shared_ptr<FXSpotQuote> getFxSpotQuote(const string& spotId, const Date& asof,
    const Loader& loader, const FXTriangulation& fxTriangulation) {

    // Tokenise the `spotId`.
    vector<string> tokens;
    split(tokens, spotId, boost::is_any_of("/"));

    // If `spotId` is like FX/RATE/<CCY_1>/<CCY_2>, try to get the quote from the `loader`.
    if (tokens.size() == 4 && tokens[0] == "FX" && tokens[1] == "RATE") {
        if (loader.has(spotId, asof)) {
            if (auto md = loader.get(spotId, asof)) {
                auto fxSpotQuote = ext::dynamic_pointer_cast<FXSpotQuote>(md);
                QL_REQUIRE(fxSpotQuote, "getFxSpotQuote: market quote " << md->name() << " not an FX spot.");
                return fxSpotQuote;
            }
        }
    }

    // Get `unitCcy`, i.e. foreign currency, and `ccy`, i.e. domestic currency.
    string unitCcy;
    string ccy;
    if (tokens.size() > 1 && tokens[0] == "FX") {
        if (tokens.size() == 3) {
            // FX/<CCY_1>/<CCY_2>
            unitCcy = tokens[1];
            ccy = tokens[2];
        } else if (tokens.size() == 4 && tokens[1] == "RATE") {
            // FX/RATE/<CCY_1>/<CCY_2>
            unitCcy = tokens[2];
            ccy = tokens[3];
        }
    } else if (tokens.size() == 1 && spotId.size() == 6) {
        // <CCY_1><CCY_2>
        unitCcy = spotId.substr(0, 3);
        ccy = spotId.substr(3);
    }
    QL_REQUIRE(!unitCcy.empty(), "getFxSpotQuote: could not determine currencies from FX spot ID " << spotId);

    // Create the FX spot quote using triangulation.
    auto spot = fxTriangulation.getQuote(unitCcy + ccy);
    return ext::make_shared<FXSpotQuote>(spot->value(), asof, spotId, MarketDatum::QuoteType::RATE, unitCcy, ccy);
}

Pillar::Choice pillarChoice(YieldCurveSegment::PillarChoice c) {
    using YCPC = YieldCurveSegment::PillarChoice;
    using QPC = QuantLib::Pillar::Choice;
    if (c == YCPC::MaturityDate || c == YCPC::StartDateAndMaturityDate) {
        return QPC::MaturityDate;
    } else if (c == YCPC::LastRelevantDate || c == YCPC::StartDateAndLastRelevantDate) {
        return QPC::LastRelevantDate;
    } else if (c == YCPC::StartDate) {
        return QPC::StartDate;
    } else if (c == YCPC::NoPillar) {
        // will not be used, return arbitrary value
        return QPC::LastRelevantDate;
    } else {
        QL_FAIL("pillarChoice: yield curve pillar choice (" << static_cast<int>(c) << ") not handled.");
    }
}

FutureQuoteMap organiseFutureQuotes(const vector<ext::shared_ptr<MarketDatum>>& quotes) {

    FutureQuoteMap result;

    for (const auto& marketQuote : quotes) {

        FutureKey key;
        if (auto mm = ext::dynamic_pointer_cast<MMFutureQuote>(marketQuote)) {
            key = {mm->ccy(), mm->expiry(), mm->contract(), mm->tenor()};
        } else if (auto oi = ext::dynamic_pointer_cast<OIFutureQuote>(marketQuote)) {
            key = {oi->ccy(), oi->contractMonth(), oi->contract(), oi->tenor()};
        } else {
            QL_FAIL("organiseFutureQuotes: internal error: can not cast future quote to "
                "MMFutureQuote or OIFutureQuote. contact dev.");
        }

        if (marketQuote->quoteType() == MarketDatum::QuoteType::PRICE) {
            auto& v = result[key];
            QL_REQUIRE(!v.price, "organiseFutureQuotes: duplicate future price quote " << marketQuote->name());
            v.price = marketQuote;
        } else if (marketQuote->quoteType() == MarketDatum::QuoteType::CONVEXITY_ADJUSTMENT) {
            auto& v = result[key];
            QL_REQUIRE(!v.convexityAdjustment, "organiseFutureQuotes: duplicate future convexity adjustment quote "
                << marketQuote->name());
            v.convexityAdjustment = marketQuote;
        } else {
            QL_FAIL("organiseFutureQuotes: quote type of future (" << marketQuote->quoteType()
                << ") must be PRICE or CONVEXITY_ADJUSTMENT.");
        }
    }

    return result;
}

} // namespace data
} // namespace ore

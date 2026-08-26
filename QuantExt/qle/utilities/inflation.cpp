/*
 Copyright (C) 2020 Quaternion Risk Management Ltd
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

#include <ql/cashflows/cpicoupon.hpp>
#include <ql/math/solvers1d/brent.hpp>
#include <ql/termstructures/inflation/interpolatedzeroinflationcurve.hpp>
#include <ql/termstructures/inflation/seasonality.hpp>
#include <qle/termstructures/inflation/cpivolatilitystructure.hpp>
#include <qle/utilities/inflation.hpp>
#include <qle/utilities/time.hpp>

using QuantLib::Date;
using QuantLib::DayCounter;
using QuantLib::Days;
using QuantLib::Frequency;
using QuantLib::Handle;
using QuantLib::InflationIndex;
using QuantLib::InflationTermStructure;
using QuantLib::inflationYearFraction;
using QuantLib::Period;
using QuantLib::Rate;
using QuantLib::Real;
using QuantLib::Time;
using QuantLib::ZeroInflationTermStructure;
using std::pow;
namespace QuantExt {

double scenarioInflationZeroRateFromModelTs(const Date& simDate, const Period tenor, const Period observationLag,
                                            const QuantLib::ext::shared_ptr<ZeroInflationIndex> index,
                                            const QuantLib::ext::shared_ptr<ZeroInflationModelTermStructure> modelTs,
                                            const CrossAssetModel::ModelType modelType, const DayCounter simulationDc) {
    
    auto zits = index->zeroInflationTermStructure();
    auto fixingDate = inflationPeriod(simDate + tenor- observationLag, zits->frequency()).first;
    auto T2_fixing = simulationDc.yearFraction(simDate, fixingDate);
    auto [baseCpi, growth] = modelTs->indexGrowth(T2_fixing);
    auto baseDateT1 = inflationPeriod(simDate - simulationLag(zits), zits->frequency()).first;
    auto tau = zits->dayCounter().yearFraction(baseDateT1, fixingDate);
    return std::pow(growth, 1.0 / tau) - 1.0;
}


double scenarioBaseCpi(const Real y, const Real z, const QuantLib::Date& date,
                       const QuantLib::ext::shared_ptr<CrossAssetModel>& model, const Size modelIdx,
                       const DayCounter& simulationDc, const QuantLib::ext::shared_ptr<ZeroInflationIndex>& index) {
    auto cpi = 1.0;
    auto zits = index->zeroInflationTermStructure();
    auto modelType = model->modelType(CrossAssetModel::AssetType::INF, modelIdx);
    if (modelType == CrossAssetModel::ModelType::JY) {
        cpi = std::exp(y);
    } else if (modelType == CrossAssetModel::ModelType::DK) {
        Date baseDate = zits->baseDate();
        Time relativeTime = simulationDc.yearFraction(zits->referenceDate(), date);
        std::tie(cpi, std::ignore) = model->infdkI(modelIdx, relativeTime, relativeTime, z, y);
        cpi *= deseasonalizeCPI(baseDate, index->fixing(baseDate), zits);

    } else {
        QL_FAIL("CrossAssetModelScenarioGenerator: expected inflation model to be JY or DK.");
    }
    return cpi;
}

Time inflationTime(const Date& date, const QuantLib::ext::shared_ptr<InflationTermStructure>& inflationTs,
                   bool indexIsInterpolated, const DayCounter& dayCounter) {

    DayCounter dc = inflationTs->dayCounter();
    if (dayCounter != DayCounter())
        dc = dayCounter;
    return inflationYearFraction(inflationTs->frequency(), indexIsInterpolated, dc, inflationTs->baseDate(), date);
}

Real inflationGrowth(const Handle<ZeroInflationTermStructure>& ts, Time t, const std::optional<DayCounter>& dc) {
    // in the simulation at time t we effectively observe the inflation zero rate at time t - simLag
    // this is due to the publishing lag of CPI indices, the simulation lag is the difference between
    // the last known cpi fixing date and today (t0).
    if (!dc.has_value())
        QL_FAIL("Not simulation day counter given");
    auto effectiveDayCounter = dc.value_or(ts->dayCounter());
    // TODO refactor this code once we refactored the yoy model curves and can get rid of the indexIsInterpolated flag
    auto lag = inflationTime(ts->referenceDate(), ts.currentLink(), true, effectiveDayCounter);
    auto effectiveObservationTime = t - lag;
    auto effectiveObservationDate = lowerDate(effectiveObservationTime, ts->referenceDate(), effectiveDayCounter);
    auto observationTime = ts->dayCounter().yearFraction(ts->referenceDate(), effectiveObservationDate);
    auto zeroRate = ts->zeroRate(observationTime);
    auto tau = ts->dayCounter().yearFraction(ts->baseDate(), effectiveObservationDate);
    return std::pow(1.0 + zeroRate, tau);
}

Real inflationGrowth(const Handle<ZeroInflationTermStructure>& ts, Time t) {
    return inflationGrowth(ts, t, ts->dayCounter());
}

Real continuousSeasonalityAdjustment(const Date& baseDate, const Date& observationDate, Rate unadjustedZeroRate,
                                     Time tau, const QuantLib::ext::shared_ptr<ZeroInflationTermStructure>& ts) {
    if (ts->seasonality() == nullptr) {
        return unadjustedZeroRate;
    }
    auto seasonCurve = QuantLib::ext::dynamic_pointer_cast<QuantLib::MultiplicativePriceSeasonality>(ts->seasonality());
    double baseFactor = seasonCurve->seasonalityFactor(baseDate);
    double obsFactor = seasonCurve->seasonalityFactor(observationDate);
    Real seasonalityAt = obsFactor / baseFactor;
    auto f = std::pow(seasonalityAt, 1. / tau);
    return (unadjustedZeroRate + 1) * f - 1.0;
}

Real seasonalizeCPI(const Date& observationDate, const Real CPI,
                    const QuantLib::Handle<ZeroInflationTermStructure>& ts) {
    return seasonalizeCPI(observationDate, CPI, ts.currentLink());
}

Real seasonalizeCPI(const Date& observationDate, const Real CPI,
                    const QuantLib::ext::shared_ptr<ZeroInflationTermStructure>& ts) {
    if (ts->seasonality() == nullptr) {
        return CPI;
    }
    auto seasonCurve = QuantLib::ext::dynamic_pointer_cast<QuantLib::MultiplicativePriceSeasonality>(ts->seasonality());
    QL_REQUIRE(seasonCurve != nullptr, "Seasonality curve is not of type MultiplicativePriceSeasonality");
    return CPI * seasonCurve->seasonalityFactor(observationDate);
}

Real deseasonalizeCPI(const Date& observationDate, const Real CPI,
                      const QuantLib::Handle<ZeroInflationTermStructure>& ts) {
    return deseasonalizeCPI(observationDate, CPI, ts.currentLink());
}

Real deseasonalizeCPI(const Date& observationDate, const Real CPI,
                      const QuantLib::ext::shared_ptr<ZeroInflationTermStructure>& ts) {
    if (ts->seasonality() == nullptr) {
        return CPI;
    }
    auto seasonCurve = QuantLib::ext::dynamic_pointer_cast<QuantLib::MultiplicativePriceSeasonality>(ts->seasonality());
    QL_REQUIRE(seasonCurve != nullptr, "Seasonality curve is not of type MultiplicativePriceSeasonality");
    QL_REQUIRE(!QuantLib::close_enough(seasonCurve->seasonalityFactor(observationDate), 0.0),
               "Seasonality factor is zero for date " << observationDate);
    return CPI / seasonCurve->seasonalityFactor(observationDate);
}

Real inflationLinkedBondQuoteFactor(const QuantLib::ext::shared_ptr<QuantLib::Bond>& bond) {
    QuantLib::Real inflFactor = 1;
    for (auto& cf : bond->cashflows()) {
        if (auto inflCpn = QuantLib::ext::dynamic_pointer_cast<QuantLib::CPICoupon>(cf)) {
            const auto& inflationIndex =
                QuantLib::ext::dynamic_pointer_cast<QuantLib::ZeroInflationIndex>(inflCpn->index());
            Date settlementDate = bond->settlementDate();
            std::pair<Date, Date> currentInflationPeriod = inflationPeriod(settlementDate, inflationIndex->frequency());
            std::pair<Date, Date> settlementFixingPeriod =
                inflationPeriod(settlementDate - inflCpn->observationLag(), inflationIndex->frequency());
            Date curveBaseDate = settlementFixingPeriod.first;
            // Date curveBaseDate = inflationIndex->zeroInflationTermStructure()->baseDate();
            Real todaysCPI = inflationIndex->fixing(curveBaseDate);
            if (inflCpn->observationInterpolation() == QuantLib::CPI::Linear) {

                std::pair<Date, Date> observationPeriod = inflationPeriod(curveBaseDate, inflationIndex->frequency());

                Real indexStart = inflationIndex->fixing(observationPeriod.first);
                Real indexEnd = inflationIndex->fixing(observationPeriod.second + 1 * QuantLib::Days);

                todaysCPI = indexStart + (settlementDate - currentInflationPeriod.first) * (indexEnd - indexStart) /
                                             (Real)(currentInflationPeriod.second - currentInflationPeriod.first);
            }
            QuantLib::Rate baseCPI = inflCpn->baseCPI();
            if (baseCPI == QuantLib::Null<QuantLib::Rate>()) {
                baseCPI =
                    QuantLib::CPI::laggedFixing(inflCpn->cpiIndex(), inflCpn->baseDate() + inflCpn->observationLag(),
                                                inflCpn->observationLag(), inflCpn->observationInterpolation());
            }
            inflFactor = todaysCPI / baseCPI;
            break;
        }
    }
    return inflFactor;
}

void addInflationIndexToMap(
    std::map<std::tuple<std::string, QuantLib::CPI::InterpolationType, QuantLib::Frequency, QuantLib::Period>,
             QuantLib::ext::shared_ptr<QuantLib::ZeroInflationIndex>>& inflationIndices,
    const QuantLib::ext::shared_ptr<QuantLib::Index>& index, QuantLib::CPI::InterpolationType interpolation,
    Frequency couponFrequency, Period observationLag) {
    if (index != nullptr) {
        const auto zInfIndex = QuantLib::ext::dynamic_pointer_cast<QuantLib::ZeroInflationIndex>(index);
        std::string name = index->name();
        const auto key = std::make_tuple(name, interpolation, couponFrequency, observationLag);
        if (zInfIndex != nullptr && inflationIndices.count(key) == 0) {
            inflationIndices[key] = zInfIndex;
        }
    }
};

std::map<std::tuple<std::string, QuantLib::CPI::InterpolationType, QuantLib::Frequency, QuantLib::Period>,
         QuantLib::ext::shared_ptr<QuantLib::ZeroInflationIndex>>
extractAllInflationUnderlyingFromBond(const QuantLib::ext::shared_ptr<QuantLib::Bond>& bond) {

    std::map<std::tuple<std::string, QuantLib::CPI::InterpolationType, Frequency, Period>,
             QuantLib::ext::shared_ptr<QuantLib::ZeroInflationIndex>>
        inflationIndices;
    if (bond != nullptr) {
        for (const auto& cf : bond->cashflows()) {
            if (auto cp = QuantLib::ext::dynamic_pointer_cast<QuantLib::CPICoupon>(cf)) {
                addInflationIndexToMap(inflationIndices, cp->index(), cp->observationInterpolation(),
                                       cp->index()->frequency(), cp->observationLag());
            } else if (auto cp = QuantLib::ext::dynamic_pointer_cast<QuantLib::CPICashFlow>(cf)) {
                addInflationIndexToMap(inflationIndices, cp->index(), cp->interpolation(), cp->frequency(),
                                       cp->observationLag());
            }
        }
    }
    return inflationIndices;
}
namespace ZeroInflation {

QuantLib::Date lastAvailableFixing(const QuantLib::InflationIndex& index, const QuantLib::Date& asof,
                                   const QuantLib::Period& contractualObservationLag) {
    Date availbilityLagFixingDate = inflationPeriod(asof - index.availabilityLag(), index.frequency()).first;
    Date contractualObservationDate = inflationPeriod(asof - contractualObservationLag, index.frequency()).first;
    Date stopDate = std::min(inflationPeriod(contractualObservationDate - 1 * QuantLib::Days, index.frequency()).first,
                             contractualObservationDate);
    Date fixingDate = std::max(availbilityLagFixingDate, contractualObservationDate);
    while (fixingDate >= stopDate) {
        if (index.hasHistoricalFixing(fixingDate)) {
            return fixingDate;
        }
        fixingDate = inflationPeriod(fixingDate - 1 * QuantLib::Days, index.frequency()).first;
    }
    QL_FAIL("No historical fixings found for index " << index.name() << " on or after " << stopDate);
}

QuantLib::Rate cpiFixing(const QuantLib::ext::shared_ptr<QuantLib::ZeroInflationIndex>& index,
                         const QuantLib::Date& maturity, const QuantLib::Period& obsLag, bool interpolated) {
    QuantLib::CPI::InterpolationType interpolation = interpolated ? QuantLib::CPI::Linear : QuantLib::CPI::Flat;
    return QuantLib::CPI::laggedFixing(index, maturity, obsLag, interpolation);
}

QuantLib::Date curveBaseDate(const bool baseDateLastKnownFixing, const QuantLib::Date& refDate,
                             const QuantLib::Period obsLagCurve, const QuantLib::Frequency curveFreq,
                             const QuantLib::ext::shared_ptr<QuantLib::InflationIndex>& index) {
    if (baseDateLastKnownFixing) {
        QL_REQUIRE(index, "can not compute curve base date based on the last known index fixing if no index provided");
        return lastAvailableFixing(*index, refDate, obsLagCurve);
    } else {
        return QuantLib::inflationPeriod(refDate - obsLagCurve, curveFreq).first;
    }
}

QuantLib::Date fixingDate(const QuantLib::Date& d, const QuantLib::Period obsLag, const QuantLib::Frequency freq,
                          bool interpolated) {
    Date obsDate = d - obsLag;
    if (!interpolated)
        obsDate = QuantLib::inflationPeriod(obsDate, freq).first;
    return obsDate;
}

bool isCPIVolSurfaceLogNormal(const QuantLib::ext::shared_ptr<QuantLib::CPIVolatilitySurface>& surface) {
    if (auto qvs = QuantLib::ext::dynamic_pointer_cast<QuantExt::CPIVolatilitySurface>(surface)) {
        return qvs->isLogNormal();
    } else {
        // QuantLib::CPIVolatilitySurface doesn't support volType so assume it's log normal
        return true;
    }
}

} // namespace ZeroInflation

} // namespace QuantExt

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

#include <qle/models/commodityschwartz2fandersenparametrization.hpp>

#include <cmath>

namespace QuantExt {

Real CommoditySchwartz2fAndersenParametrization::direct(const Size i, const Real x) const {
    return i < 2 || i == 3 ? x * x : x;
}

Real CommoditySchwartz2fAndersenParametrization::inverse(const Size i, const Real y) const {
    return i < 2 || i == 3 ? std::sqrt(y) : y;
}

CommoditySchwartz2fAndersenParametrization::CommoditySchwartz2fAndersenParametrization(
    const QuantLib::Currency& currency, const std::string& name, const Handle<QuantExt::PriceTermStructure>& priceCurve,
    const Handle<Quote>& fxSpotToday, const Real& sigmaShort, const Real& sigmaLong, const Real& correlation,
    const Real& meanReversion, const Array& times, const Array& seasonality, const bool extrapolateSeasonality,
    const Array& periodicSeasonalityPillars, const Real periodLength, const Array& periodicSeasonalityInitialValues,
    bool driftFreeState)
    : CommoditySchwartzNfConstantParametrizationWithSeasonality(2, 2, currency, name, priceCurve, fxSpotToday,
                                                                  driftFreeState),
      sigmaShort_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      sigmaLong_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      correlation_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      meanReversion_(QuantLib::ext::make_shared<PseudoParameter>(1)) {

    sigmaShort_->setParam(0, inverse(0, sigmaShort));
    sigmaLong_->setParam(0, inverse(1, sigmaLong));
    correlation_->setParam(0, inverse(2, correlation));
    meanReversion_->setParam(0, inverse(3, meanReversion));

    QL_REQUIRE(times.size() == seasonality.size(), "CommoditySchwartz2fAndersenParametrization: times size ("
                                                     << times.size() << ") not consistent with seasonality size ("
                                                     << seasonality.size() << ")");
    extrapolateSeasonality_ = extrapolateSeasonality;
    times_ = times;
    season_ = QuantLib::ext::make_shared<PseudoParameter>(times.size());
    for (Size i = 0; i < seasonality.size(); ++i)
        season_->setParam(i, inverse(4 + i, seasonality[i]));

    if (extrapolateSeasonality_) {
        periodicSeasonalityTimes_ = periodicSeasonalityPillars;
        periodicSeasonality_ = QuantLib::ext::make_shared<PseudoParameter>(periodicSeasonalityPillars.size());
        for (Size i = 0; i < periodicSeasonalityPillars.size(); ++i)
            periodicSeasonality_->setParam(i, periodicSeasonalityInitialValues[i]);
    }
}

QuantLib::Size CommoditySchwartz2fAndersenParametrization::seasonalityIndex(const QuantLib::Size i,
                                                                               const QuantLib::Size timeIndex) const {
    return timeIndex == 0 ? timeIndex : timeIndex - 1;
}

double CommoditySchwartz2fAndersenParametrization::seasonalityComp(const QuantLib::Size i,
                                                                     const QuantLib::Size timeIndex) const {
    return std::exp(season_->params()[seasonalityIndex(0, timeIndex)]);
}

double CommoditySchwartz2fAndersenParametrization::periodicSeasonalityComp(const QuantLib::Size i,
                                                                              const QuantLib::Time t) const {
    return extrapolateSeasonality_
               ? std::exp(periodicSeasonality_->params()[seasonalityIndex(0, periodicSeasonalityTimeIndex(t))])
               : 1.0;
}

double CommoditySchwartz2fAndersenParametrization::sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const {
    if (i == 0 && j == 0)
        return direct(0, sigmaShort_->params()[0]) * direct(2, correlation_->params()[0]) - direct(1, sigmaLong_->params()[0]);
    else if (i == 0 && j == 1)
        return direct(1, sigmaLong_->params()[0]);
    else if (i == 1 && j == 0)
        return direct(0, sigmaShort_->params()[0]) *
               std::sqrt(1 - direct(2, correlation_->params()[0]) * direct(2, correlation_->params()[0]));
    else if (i == 1 && j == 1)
        return 0.0;
    else
        QL_FAIL("CommoditySchwartz2fAndersenParametrization::sigmaComp(): index out of bounds");
}

double CommoditySchwartz2fAndersenParametrization::kappaComp(const QuantLib::Size i) const {
    return i == 0 ? direct(3, meanReversion_->params()[0]) : 0.0;
}

const QuantLib::ext::shared_ptr<Parameter> CommoditySchwartz2fAndersenParametrization::parameter(const Size i) const {
    QL_REQUIRE(i < 6, "parameter " << i << " does not exist, only have 0, 1, 2, 3, 4 and 5");

    if (i == 0)
        return sigmaShort_;
    else if (i == 1)
        return sigmaLong_;
    else if (i == 2)
        return correlation_;
    else if (i == 3)
        return meanReversion_;
    else if (i == 4)
        return season_;
    else if (i == 5)
        return periodicSeasonality_;
    else
        QL_FAIL("CommoditySchwartz2fAndersenParametrization::parameter(): index out of bounds");
}

Size CommoditySchwartz2fAndersenParametrization::numberOfParameters() const {
    return !extrapolateSeasonality_ ? 5 : 6;
}

void CommoditySchwartz2fAndersenParametrization::update() const {
    Parametrization::update();
}

double CommoditySchwartz2fAndersenParametrization::sigmaShort() const {
    return direct(0, sigmaShort_->params()[0]);
}

double CommoditySchwartz2fAndersenParametrization::sigmaLong() const {
    return direct(1, sigmaLong_->params()[0]);
}

double CommoditySchwartz2fAndersenParametrization::correlation() const {
    return direct(2, correlation_->params()[0]);
}

double CommoditySchwartz2fAndersenParametrization::meanReversion() const {
    return direct(3, meanReversion_->params()[0]);
}

Array CommoditySchwartz2fAndersenParametrization::seasonality2fAndersen() const {
    return season_->params();
}

double CommoditySchwartz2fAndersenParametrization::seasonality2fAndersen(const QuantLib::Time t) const {
    return season_->params()[seasonalityIndex(0, timeIndex(t))];
}

const Array& CommoditySchwartz2fAndersenParametrization::parameterTimes(const Size i) const {
    QL_REQUIRE(i < 6, "parameter " << i << " does not exist, only have 0, 1, 2, 3, 4 and 5");
    return times_;
}

} // namespace QuantExt

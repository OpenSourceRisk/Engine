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

#include <qle/models/commodityschwartznfconstantparametrizationwithseasonality.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>

namespace QuantExt {

CommoditySchwartzNfConstantParametrizationWithSeasonality::
    CommoditySchwartzNfConstantParametrizationWithSeasonality(
        const QuantLib::Currency& currency, const std::string& name,
        const Handle<QuantExt::PriceTermStructure>& priceCurve, const Handle<Quote>& fxSpotToday,
        const QuantLib::Matrix& sigma, const QuantLib::Array& kappa, const QuantLib::Array& times,
        const std::vector<Array>& seasonality, const bool extrapolateSeasonality,
        const Array& periodicSeasonalityPillars, const Real periodLength,
        const std::vector<Array>& periodicSeasonalityInitialValues, bool driftFreeState)
    : CommoditySchwartzNfConstantParametrization(currency, name, priceCurve, fxSpotToday, sigma, kappa, driftFreeState),
      times_(times), seasonality_(QuantLib::ext::make_shared<PseudoParameter>(this->n_ * times.size())),
      extrapolateSeasonality_(extrapolateSeasonality), periodLength_(periodLength),
      periodicSeasonalityTimes_(periodicSeasonalityPillars),
      periodicSeasonality_(QuantLib::ext::make_shared<PseudoParameter>(this->n_ * periodicSeasonalityPillars.size())) {

    for (Size i = 1; i < times_.size(); ++i) {
        QL_REQUIRE(times_[i] > times_[i - 1], "CommoditySchwartzNfConstantParametrizationWithSeasonality: times array must be strictly increasing");
    }

    QL_REQUIRE(seasonality.size() == times_.size(), "CommoditySchwartzNfConstantParametrizationWithSeasonality: seasonality vector ("
                                                      << seasonality.size() << ") not consistent with times ("
                                                      << times_.size() << ")");

    QL_REQUIRE(seasonality.front().size() == kappa.size(),
               "CommoditySchwartzNfConstantParametrizationWithSeasonality: seasonality (" << seasonality.size()
                                                     << ") not consistent with kappa (" << kappa.size() << ")");

    QL_REQUIRE(!extrapolateSeasonality_ || periodLength > 0.0, "CommoditySchwartzNfConstantParametrizationWithSeasonality: period length must be positive");

    QL_REQUIRE(!extrapolateSeasonality_ ||
                   (!periodicSeasonalityTimes_.empty() && periodicSeasonalityTimes_.size() <= times_.size()),
               "CommoditySchwartzNfConstantParametrizationWithSeasonality: number of periodic seasonality pillars must "
               "not exceed number of times");
    QL_REQUIRE(!extrapolateSeasonality_ ||
                   (periodicSeasonalityInitialValues.size() == periodicSeasonalityTimes_.size()),
               "CommoditySchwartzNfConstantParametrizationWithSeasonality: number of periodic seasonality initial values must "
               "match number of periodic seasonality pillars");

    for (Size i = 0; i < seasonality.front().size(); ++i)
        for (Size k = 0; k < times_.size(); ++k)
            seasonality_->setParam(seasonalityIndex(i, k), seasonality[k][i]);

    if (extrapolateSeasonality_) {
        for (Size i = 0; i < periodicSeasonalityInitialValues.front().size(); ++i) {
            for (Size k = 0; k < periodicSeasonalityTimes_.size(); ++k) {
                periodicSeasonality_->setParam(periodicSeasonalityIndex(i, k), periodicSeasonalityInitialValues[k][i]);
            }
        }
    }
}

CommoditySchwartzNfConstantParametrizationWithSeasonality::CommoditySchwartzNfConstantParametrizationWithSeasonality(
    const QuantLib::Size n, const QuantLib::Size m, const QuantLib::Currency& currency, const std::string& name,
    const Handle<QuantExt::PriceTermStructure>& priceCurve, const Handle<Quote>& fxSpotToday, bool driftFreeState)
    : CommoditySchwartzNfConstantParametrization(n, m, currency, name, priceCurve, fxSpotToday, driftFreeState) {
    QL_REQUIRE(n == m, "CommoditySchwartzNfConstantParametrizationWithSeasonality: dimensions n and m must be equal");
}

QuantLib::Size
CommoditySchwartzNfConstantParametrizationWithSeasonality::periodicSeasonalityTimeIndex(QuantLib::Time t) const {
    double tau = std::fmod(t, periodLength_);
    Time effective = tau <= periodicSeasonalityTimes_.back() ? tau : 0.0;
    return std::min<Size>(
        std::distance(
            periodicSeasonalityTimes_.begin(),
            std::upper_bound(periodicSeasonalityTimes_.begin(), periodicSeasonalityTimes_.end(), effective)),
        periodicSeasonalityTimes_.size() - 1);
}

QuantLib::Size CommoditySchwartzNfConstantParametrizationWithSeasonality::periodicSeasonalityIndex(
    const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return periodicSeasonalityTimes_.size() * i + timeIndex;
}

QuantLib::Size CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonalityIndex(
    const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return times_.size() * i + timeIndex;
}

QuantLib::Size CommoditySchwartzNfConstantParametrizationWithSeasonality::timeIndex(const QuantLib::Time t) const {
    return std::min<Size>(std::distance(times_.begin(), std::upper_bound(times_.begin(), times_.end(), t)),
                          times_.size() - 1);
}

QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonality_ind(const QuantLib::Size k) const {
    Array res(this->n_);
    for (Size i = 0; i < this->n_; ++i)
        res[i] = seasonalityComp(i, k);
    return res;
}

QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonality(const QuantLib::Time t) const {
    std::cout << "seasonality: t = " << t << std::endl;
    std::cout << "seasonality: timeIndex(t) = " << timeIndex(t) << std::endl;
    std::cout << "seasonality: seasonality_ind(timeIndex(t)) = " << seasonality_ind(timeIndex(t)) << std::endl;
    return seasonality_ind(timeIndex(t));
}

double CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonalityComp(
    const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return std::exp(seasonality_->params()[seasonalityIndex(i, timeIndex)]);
}

double CommoditySchwartzNfConstantParametrizationWithSeasonality::periodicSeasonalityComp(
    const QuantLib::Size i, const QuantLib::Time t) const {
    return extrapolateSeasonality_
               ? std::exp(periodicSeasonality_->params()[periodicSeasonalityIndex(i, periodicSeasonalityTimeIndex(t))])
               : 1.0;
}

QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::M(const QuantLib::Time t,
                                                                               const QuantLib::Time T) const {
    QL_REQUIRE(t <= T, "CommoditySchwartzNfConstantParametrization::m(" << t << "," << T << ") invalid, expected t < T");
    QuantLib::Array g(this->n_, 1.0);
    Size timeIdx = timeIndex(T);
    for (Size i = 0; i < this->n_; ++i)
        g[i] = std::exp(-this->kappaComp(i) * (T - t)) * seasonalityComp(i, timeIdx) * periodicSeasonalityComp(i, T);
    return g;
}

const QuantLib::ext::shared_ptr<Parameter>
CommoditySchwartzNfConstantParametrizationWithSeasonality::parameter(const Size i) const {
    QL_REQUIRE(i < 4, "parameter " << i << " does not exist, only have 0, 1, 2 and 3");

    if (i == 0 || i == 1)
        return CommoditySchwartzNfConstantParametrization::parameter(i);
    else if (i == 2)
        return seasonality_;
    else if (i == 3)
        return periodicSeasonality_;
    else
        QL_FAIL("parameter " << i << " does not exist, only have 0, 1, 2 and 3");
}

Size CommoditySchwartzNfConstantParametrizationWithSeasonality::numberOfParameters() const {
    return !extrapolateSeasonality_ ? 3 : 4;
}

} // namespace QuantExt

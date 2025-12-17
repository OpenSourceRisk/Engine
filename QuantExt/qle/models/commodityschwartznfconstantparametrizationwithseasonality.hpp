/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

/*! \file commodityschwartznfconstantparametrizationwithseasonality.hpp
    \brief Commodity Schwartz n factor parametrization with constant mean-reversion and vol and piecewise constant seasonality
    \ingroup models
*/

#pragma once

#include <qle/models/commodityschwartznfconstantparametrization.hpp>

namespace QuantExt {

//! Commodity Schwartz n factor parametrization with constant mean-reversion and vol and piecewise constant seasonality
/*! \ingroup models
 */
class CommoditySchwartzNfConstantParametrizationWithSeasonality : public CommoditySchwartzNfConstantParametrization {
public:
    CommoditySchwartzNfConstantParametrizationWithSeasonality(const QuantLib::Currency& currency,
                                               const std::string& name,
                                               const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                               const Handle<Quote>& fxSpotToday,
                                               const QuantLib::Matrix& sigma, 
                                               const QuantLib::Array& kappa,
                                               const QuantLib::Array& times,
                                               const std::vector<Array>& seasonality,
                                               bool driftFreeState = false);

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    QuantLib::Array M(const QuantLib::Time t, const QuantLib::Time T) const override;
    QuantLib::Array seasonality(const QuantLib::Time t) const;
    //! 2 parameters sigma, kappa, seasonality
    Size numberOfParameters() const override { return 3;}
protected:
    CommoditySchwartzNfConstantParametrizationWithSeasonality(const QuantLib::Size n, const QuantLib::Size m,
                                               const QuantLib::Currency& currency,
                                               const std::string& name,
                                               const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                               const Handle<Quote>& fxSpotToday,
                                               bool driftFreeState = false);
    QuantLib::Size timeIndex(const QuantLib::Time t) const;
    virtual QuantLib::Array seasonality_ind(const QuantLib::Size timeIndex) const;
    virtual QuantLib::Size seasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const;
    virtual double seasonalityComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const;

    QuantLib::Array times_; 
    QuantLib::ext::shared_ptr<PseudoParameter> seasonality_;  
};

// implementation
inline CommoditySchwartzNfConstantParametrizationWithSeasonality::CommoditySchwartzNfConstantParametrizationWithSeasonality(const QuantLib::Currency& currency,
                                                                                       const std::string& name,
                                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                                       const Handle<Quote>& fxSpotToday,
                                                                                       const QuantLib::Matrix& sigma, 
                                                                                       const QuantLib::Array& kappa,
                                                                                       const QuantLib::Array& times,
                                                                                       const std::vector<Array>& seasonality,
                                                                                       bool driftFreeState)                                                                                       
    :CommoditySchwartzNfConstantParametrization(currency, name, priceCurve, fxSpotToday, sigma, kappa, driftFreeState),
    times_(times),
    seasonality_(QuantLib::ext::make_shared<PseudoParameter>(this->n_ * times.size())) {
    
    for (Size i = 1; i < times_.size(); ++i) {
        QL_REQUIRE(times_[i] > times_[i - 1], "CommoditySchwartzNfConstantParametrizationWithSeasonality: times array must be strictly increasing");
    }

    QL_REQUIRE(seasonality.size() == times_.size(), "CommoditySchwartzNfConstantParametrizationWithSeasonality: seasonality vector ("
                                                      << seasonality.size() << ") not consistent with times ("
                                                      << times_.size() << ")");

    QL_REQUIRE(seasonality.front().size() == kappa.size(),
               "CommoditySchwartzNfConstantParametrizationWithSeasonality: seasonality (" << seasonality.size() 
                                                     << ") not consistent with kappa (" << kappa.size() << ")");

    for (Size i = 0; i < seasonality.front().size(); ++i)
        for (Size k = 0; k < times_.size(); ++k)
            seasonality_->setParam(seasonalityIndex(i, k), seasonality[k][i]);
}

// implementation
inline CommoditySchwartzNfConstantParametrizationWithSeasonality::CommoditySchwartzNfConstantParametrizationWithSeasonality(const QuantLib::Size n, const QuantLib::Size m,
                                                                                       const QuantLib::Currency& currency,
                                                                                       const std::string& name,
                                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                                       const Handle<Quote>& fxSpotToday,
                                                                                       bool driftFreeState)                                                                                       
    :CommoditySchwartzNfConstantParametrization(n, m, currency, name, priceCurve, fxSpotToday, driftFreeState) {
    
    QL_REQUIRE(n == m, "CommoditySchwartzNfConstantParametrizationWithSeasonality: dimensions n and m must be equal");
}

inline QuantLib::Size CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return times_.size() * i + timeIndex;
}

inline QuantLib::Size CommoditySchwartzNfConstantParametrizationWithSeasonality::timeIndex(const QuantLib::Time t) const {
    return std::distance(times_.begin(), std::lower_bound(times_.begin(), times_.end(), t)); //rcll
}

inline QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonality_ind(const QuantLib::Size k) const {
    Array res(this->n_);
    for (Size i = 0; i < this->n_; ++i)
        res[i] = seasonalityComp(i, k);
    return res;
}

inline QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonality(const QuantLib::Time t) const {
    return seasonality_ind(timeIndex(t));
}

inline double CommoditySchwartzNfConstantParametrizationWithSeasonality::seasonalityComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return std::exp(seasonality_->params()[seasonalityIndex(i, timeIndex)]);
}

inline QuantLib::Array CommoditySchwartzNfConstantParametrizationWithSeasonality::M(const QuantLib::Time t, const QuantLib::Time T) const {
    QL_REQUIRE(t <= T, "CommoditySchwartzNfConstantParametrization::m(" << t << "," << T << ") invalid, expected t < T");
    QuantLib::Array g(this->n_, 1.0);
    Size timeIdx = timeIndex(T);
    for (Size i = 0; i < this->n_; ++i) 
        g[i] = std::exp(-this->kappaComp(i) * (T - t)) * seasonalityComp(i, timeIdx);
    return g;
}

inline const QuantLib::ext::shared_ptr<Parameter> CommoditySchwartzNfConstantParametrizationWithSeasonality::parameter(const Size i) const {
    QL_REQUIRE(i < 3, "parameter " << i << " does not exist, only have 0, 1 and 2");

    if (i == 0)
        return CommoditySchwartzNfConstantParametrization::parameter(i);
    else if (i == 1)
        return CommoditySchwartzNfConstantParametrization::parameter(i);
    else if (i == 2)
        return seasonality_;
    else
        QL_FAIL("parameter " << i << " does not exist, only have 0, 1 and 2");
}
} // namespace QuantExt

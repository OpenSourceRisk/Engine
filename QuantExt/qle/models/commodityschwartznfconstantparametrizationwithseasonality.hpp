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
                                               const bool extrapolateSeasonality, 
                                               const Array& periodicSeasonalityPillars,
                                               const Real periodLength,
                                               const std::vector<Array>& periodicSeasonalityInitialValues,
                                               const bool driftFreeState = false);

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    QuantLib::Array M(const QuantLib::Time t, const QuantLib::Time T) const override;
    QuantLib::Array seasonality(const QuantLib::Time t) const;
    //! 3 parameters sigma, kappa, seasonality
    Size numberOfParameters() const override;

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
    virtual double periodicSeasonalityComp(const QuantLib::Size i, const QuantLib::Time t) const;
    //! Reduce t into [0, periodLength) by modulo.
    QuantLib::Size periodicSeasonalityTimeIndex(QuantLib::Time t) const;
    virtual QuantLib::Size periodicSeasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const;

    QuantLib::Array times_; 
    QuantLib::ext::shared_ptr<PseudoParameter> seasonality_;  
    bool extrapolateSeasonality_ = false;
    Real periodLength_ = 1.0;
    QuantLib::Array periodicSeasonalityTimes_;
    QuantLib::ext::shared_ptr<PseudoParameter> periodicSeasonality_;
};
} // namespace QuantExt

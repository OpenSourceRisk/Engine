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

/*! \file CommoditySchwartz2fAndersenParametrization.hpp
    \brief Commodity Schwartz 2F Andersen Parametrization
           see Andersen (2008): Markov Models for Commodity Futures: Theory and Practice.
           or Commodity model paper section 2.5
    \ingroup models
*/

#pragma once

#include <qle/models/commodityschwartznfconstantparametrizationwithseasonality.hpp>

namespace QuantExt {

//! Commodity Schwartz 2F Andersen Parametrization
/*! \ingroup models
 */
class CommoditySchwartz2fAndersenParametrization : public CommoditySchwartzNfConstantParametrizationWithSeasonality {
public:
    CommoditySchwartz2fAndersenParametrization(const QuantLib::Currency& currency,
                                               const std::string& name,
                                               const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                               const Handle<Quote>& fxSpotToday,
                                               const Real& sigmaShort, 
                                               const Real& sigmaLong,  
                                               const Real& correlation,
                                               const Real& meanReversion,
                                               const Array& times, 
                                               const Array& seasonality,
                                               const bool extrapolateSeasonality, 
                                               const Array& periodicSeasonalityPillars,
                                               const Real periodLength,
                                               const Array& periodicSeasonalityInitialValues,
                                               bool driftFreeState = false);

    //! Inspector for current value of the model parameter vector (inverse values)                                           
    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;

    //! 5 parameters sigmaS, sigmaL, rho, kappa, seasonality and optional 6th parameter for periodic seasonality
    Size numberOfParameters() const override;
    void update() const override;
    double sigmaShort() const;
    double sigmaLong() const;
    double correlation() const;
    double meanReversion() const;
    Array seasonality2fAndersen() const;
    double seasonality2fAndersen(const QuantLib::Time t) const;
    //! Inspector for parameter time grid
    const Array& parameterTimes(const Size i) const override;
private:
    double sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const override;
    double kappaComp(const QuantLib::Size i) const override;
    double seasonalityComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const override;
    double periodicSeasonalityComp(const QuantLib::Size i, const QuantLib::Time t) const override;
    QuantLib::Size seasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const override;
    
    Real direct(const Size i, const Real x) const override;
    Real inverse(const Size i, const Real y) const override;

    QuantLib::ext::shared_ptr<PseudoParameter> sigmaShort_, sigmaLong_, correlation_, meanReversion_, season_, periodicSeasonality_;
};

} // namespace QuantExt

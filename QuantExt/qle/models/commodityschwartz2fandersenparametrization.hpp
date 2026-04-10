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
                                               bool driftFreeState = false,
                                               const QuantLib::ext::shared_ptr<QuantLib::Constraint>& sigmaShortConstraint = QuantLib::ext::make_shared<QuantLib::NoConstraint>(),
                                               const QuantLib::ext::shared_ptr<QuantLib::Constraint>& sigmaLongConstraint = QuantLib::ext::make_shared<QuantLib::NoConstraint>());

    //! Inspector for current value of the model parameter vector (inverse values)                                           
    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;

    //! 5 parameters sigmaS, sigmaL, rho, kappa, seasonality
    Size numberOfParameters() const override { return 5;}
    //
    void update() const override;
    double sigmaShort() const { return sigmaShort_->params()[0]; }
    double sigmaLong() const { return sigmaLong_->params()[0]; }
    double correlation() const { return correlation_->params()[0]; }
    double meanReversion() const { return meanReversion_->params()[0]; }
    Array seasonality2fAndersen() const { return season_->params(); }
    double seasonality2fAndersen(const QuantLib::Time t) const { return season_->params()[seasonalityIndex(0, timeIndex(t))]; }
    //! Inspector for parameter time grid
    const Array& parameterTimes(const Size i) const override;
private:
    double sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const override;
    double kappaComp(const QuantLib::Size i) const override;
    double seasonalityComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const override;
    QuantLib::Size seasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const override;
    
    Real direct(const Size i, const Real x) const override;
    Real inverse(const Size i, const Real y) const override;

    QuantLib::ext::shared_ptr<PseudoParameter> sigmaShort_, sigmaLong_, correlation_, meanReversion_, season_;
};
// implementation

inline Real CommoditySchwartz2fAndersenParametrization::direct(const Size i, const Real x) const { 
    if (i < 2 || i == 3)      
        return x * x;
    else 
        return x;
}

inline Real CommoditySchwartz2fAndersenParametrization::inverse(const Size i, const Real y) const {   
    if (i < 2 || i == 3)  
        return std::sqrt(y);
    else 
        return y;
}

inline CommoditySchwartz2fAndersenParametrization::CommoditySchwartz2fAndersenParametrization(const QuantLib::Currency& currency,
                                                                                       const std::string& name,
                                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                                       const Handle<Quote>& fxSpotToday,
                                                                                       const Real& sigmaShort, 
                                                                                       const Real& sigmaLong,  
                                                                                       const Real& correlation,
                                                                                       const Real& meanReversion,
                                                                                       const Array& times, 
                                                                                       const Array& seasonality,
                                                                                       bool driftFreeState,
                                                                                       const QuantLib::ext::shared_ptr<QuantLib::Constraint>& sigmaShortConstraint,
                                                                                       const QuantLib::ext::shared_ptr<QuantLib::Constraint>& sigmaLongConstraint)                                                                                
    :CommoditySchwartzNfConstantParametrizationWithSeasonality(2, 2, currency, name, priceCurve, fxSpotToday, driftFreeState),
    sigmaShort_(QuantLib::ext::make_shared<PseudoParameter>(1, *sigmaShortConstraint )), 
    sigmaLong_(QuantLib::ext::make_shared<PseudoParameter>(1, *sigmaLongConstraint)), 
    correlation_(QuantLib::ext::make_shared<PseudoParameter>(1)), 
    meanReversion_(QuantLib::ext::make_shared<PseudoParameter>(1)) {
    
    sigmaShort_->setParam(0, inverse(0, sigmaShort));
    sigmaLong_->setParam(0, inverse(0, sigmaLong));
    correlation_->setParam(0, inverse(0, correlation));
    meanReversion_->setParam(0, inverse(0, meanReversion));
    
    QL_REQUIRE(times.size() == seasonality.size(), "CommoditySchwartz2fAndersenParametrization: times size (" << times.size() << ") not consistent with seasonality size (" << seasonality.size() << ")");
    // one seasonality parameter for both factors per each time point
    times_ = times;
    season_ = QuantLib::ext::make_shared<PseudoParameter>(times.size()); 
    for (Size i = 0; i < seasonality.size(); ++i)
        season_->setParam(i, inverse(4+i, seasonality[i]));
}

inline QuantLib::Size CommoditySchwartz2fAndersenParametrization::seasonalityIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return timeIndex == 0 ? timeIndex : timeIndex - 1; //lcll 
}

inline double CommoditySchwartz2fAndersenParametrization::seasonalityComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return std::exp(season_->params()[seasonalityIndex(0, timeIndex)]);// same seasonality for both factors, i.e. time stationary correlation structure, See Andersein (2008) section 7.5
}

inline double CommoditySchwartz2fAndersenParametrization::sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const {
    if (i == 0 && j == 0)
        return direct(0, sigmaShort_->params()[0]) * direct(0, correlation_->params()[0]) - direct(0, sigmaLong_->params()[0]); //h1 eq. 4.19
    else if (i == 0 && j == 1)
        return direct(0, sigmaLong_->params()[0]); //h_infty  eq. 4.18
    else if (i == 1 && j == 0)
        return direct(0, sigmaShort_->params()[0]) * std::sqrt(1 - direct(0, correlation_->params()[0]) * direct(0, correlation_->params()[0])); //h2 eq. 4.20
    else if (i == 1 && j == 1)
        return 0.0;
    else
        QL_FAIL("CommoditySchwartz2fAndersenParametrization::sigmaComp(): index out of bounds");
}

inline double CommoditySchwartz2fAndersenParametrization::kappaComp(const QuantLib::Size i) const {
    if (i == 0)
        return direct(0, meanReversion_->params()[0]); // kappa for short term factor
    else
        return  0.0;  // kappa for long term factor
}

inline const QuantLib::ext::shared_ptr<Parameter> CommoditySchwartz2fAndersenParametrization::parameter(const Size i) const {
    QL_REQUIRE(i < 5, "parameter " << i << " does not exist, only have 0, 1, 2, 3 and 4");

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
    else
        QL_FAIL("CommoditySchwartz2fAndersenParametrization::parameter(): index out of bounds");
}

inline void CommoditySchwartz2fAndersenParametrization::update() const {
    Parametrization::update();
}

inline const Array& CommoditySchwartz2fAndersenParametrization::parameterTimes(const Size i) const {
    QL_REQUIRE(i < 5, "parameter " << i << " does not exist, only have 4");
    return times_;
}

} // namespace QuantExt

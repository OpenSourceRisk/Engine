/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

/*! \file CommoditySchwartzPiecewiseConstantParametrization.hpp
    \brief Schwartz commodity model parametrization
    \ingroup models
*/

#ifndef quantext_com_schwartz_piecewiseconstant_parametrization_hpp
#define quantext_com_schwartz_piecewiseconstant_parametrization_hpp

#include <ql/handle.hpp>
#include <qle/termstructures/pricetermstructure.hpp>
#include <qle/models/piecewiseconstanthelper.hpp>
#include <qle/models/commodityschwartzparametrization.hpp>

namespace QuantExt {
//! COM Schwartz parametrization
/*! COM parametrization for the Schwartz (1997) mean-reverting one-factor model
    with log-normal forward price dynamics and forward volatility sigma * exp(-kappa*(T-t)):
    dF(t,T) / F(t,T) = exp(b(T)) * sigma * exp(-kappa * (T-t)) * dW    
    where b is a piecewise constant seasonality adjustment factor.
    
    The model can be propagated in terms of an artificial spot price process of the form 
    S(t) = A(t) * exp(B(t) * X(t))
    where    
        dX(t) = -kappa * X(t) * dt + sigma * dW(t)
        X(t) - X(s) = -X(s) * (1 - exp(-kappa*(t-s)) + int_s^t sigma * exp(-kappa*(t-u)) dW(u)
        E[X(t)|s] = X(s) * exp(-kappa*(t-s))
        Var[X(t)-X(s)|s] = sigma^2 * (1 - exp(-2*kappa*(t-s))) / (2*kappa)

    The stochastic future price curve in terms of X(t) is
        F(t,T) = F(0,T) * exp(b(T)) * exp( X(t) * exp(-kappa*(T-t) - 1/2 * (V(0,T) - V(t,T))
    with
        V(t,T) = sigma^2 * exp(b(T)) *(1 - exp(-2*kappa*(T-t))) / (2*kappa)
    and
        Var[ln F(T,T)] = VaR[X(T)] 

    Instead of state variable X we can use 
        Y(t) = exp(kappa * t) * X(t) 
    with drift-free
        dY(t) = sigma * exp(kappa * t) * dW
        Y(t) = int_0^t sigma * exp(kappa * s) * dW(s)
        Var[Y(t)] = sigma^2 * (exp(2*kappa*t) - 1) / (2*kappa)
        Var[Y(t)-Y(s)|s] = int_s^t sigma * exp(kappa * u) * dW(u) = Var[Y(t)] - Var[Y(s)]
    The stochastic future price curve in terms of Y(t) is 
        F(t,T) = F(0,t) * exp( Y(t) * exp(-kappa*T) - 1/2 * (V(0,T) - V(t,T))

    \ingroup models
*/
class CommoditySchwartzPiecewiseConstantParametrization : public CommoditySchwartzParametrization,
                                                          private PiecewiseConstantHelper11 {
public:
    
    CommoditySchwartzPiecewiseConstantParametrization(
        const Currency& currency, const std::string& name, const Handle<QuantExt::PriceTermStructure>& priceCurve,
        const Handle<Quote>& fxSpotToday, const Real sigma, const Real kappa, const Array& aTimes, const Array& a,
        const QuantLib::ext::shared_ptr<QuantLib::Constraint>& aConstraint, bool driftFreeState);

    /*! The currency refers to the commodity currency, the
    fx spot is as of today (i.e. the discounted spot) */
    CommoditySchwartzPiecewiseConstantParametrization(const Currency& currency, const std::string& name,
                                     const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                     const Handle<Quote>& fxSpotToday, 
                                     const Real sigma, const Real kappa, const Array& aTimes, const Array& a, 
                                     const bool extrapolateSeasonality, const Array& periodicSeasonalityPillars,
                                     const Real periodLength, const Array& periodicSeasonalityInitialValues,
                                     const QuantLib::ext::shared_ptr<QuantLib::Constraint>& aConstraint = QuantLib::ext::make_shared<QuantLib::NoConstraint>(),
                                     bool driftFreeState = false);

    Size numberOfParameters() const override { return extrapolateSeasonality_ ? 4 : 3; }

    //! Reduce t into [0, periodLength) by modulo.
    Time seasonalPhase(Time t) const;

    //! State variable variance on [0, t]
    Real variance(const Time t) const override;
    //! State variable Y's diffusion at time t: sigma * exp(kappa * t)
    Real sigma(const Time t) const override;
    //! Inspector for the current value of model parameter sigma (direct)
    Real sigmaParameter() const override;
    //! Inspector for the current value of model parameter kappa (direct)
    Real kappaParameter() const override;
    //! Inspector for the current value of model parameter a(T) (direct)
    Real a(const QuantLib::Time t) const override;
    //! Inspector for the current value of model parameter m(T):= exp(a(T)) (direct)
    Real m(const QuantLib::Time t) const override;
    Real VtT(Real t, Real T) override;
    
    //! Inspector for current value of the model parameter vector (inverse values)
    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    //! Inspector for parameter time grid
    const Array& parameterTimes(const Size i) const override;
    void updateParametrization() const override;
protected:
    Real direct(const Size i, const Real x) const override;
    Real inverse(const Size i, const Real y) const override;
    
    const QuantLib::ext::shared_ptr<PseudoParameter> sigma_;
    const QuantLib::ext::shared_ptr<PseudoParameter> kappa_;
    bool extrapolateSeasonality_ = false;
    Real periodLength_ = 1.0;

private:
    void initialize(const Array& a, const Array& periodicSeasonalityInitialValues);
};

// inline
inline void
CommoditySchwartzPiecewiseConstantParametrization::initialize(const Array& a,
                                                              const Array& periodicSeasonalityInitialValues) {
    QL_REQUIRE(PiecewiseConstantHelper11::helper1().t().size() == a.size(),
               "a size (" << a.size() << ") inconsistent to times size ("
                          << PiecewiseConstantHelper11::helper1().t().size() << ")");
    for (Size i = 0; i < a.size(); ++i) {
        PiecewiseConstantHelper11::helper1().p()->setParam(i, inverse(i + 2, a[i]));
    }
    if (extrapolateSeasonality_) {
        for (Size k = 0; k < periodicSeasonalityInitialValues.size(); ++k)
            PiecewiseConstantHelper11::helper2().p()->setParam(k, periodicSeasonalityInitialValues[k]);
    }
}

inline void CommoditySchwartzPiecewiseConstantParametrization::updateParametrization() const {
    Parametrization::updateParametrization();
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::direct(const Size i, const Real x) const { 
    if (i==0 || i==1)
        return x * x; 
    else if (i==2)
        return PiecewiseConstantHelper11::helper1().direct(x);
    else
        return PiecewiseConstantHelper11::helper2().direct(x);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::inverse(const Size i, const Real y) const {   
    if (i==0 || i==1)
        return std::sqrt(y); 
    else if (i==2)
        return PiecewiseConstantHelper11::helper1().inverse(y);
    else 
        return PiecewiseConstantHelper11::helper2().inverse(y);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::m(const QuantLib::Time t) const{
    return std::exp(a(t));
}

inline Time CommoditySchwartzPiecewiseConstantParametrization::seasonalPhase(const Time t) const {
    return std::fmod(t, periodLength_);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::a(const QuantLib::Time t) const {
    Real base = PiecewiseConstantHelper11::helper1().y(t);
    if (!extrapolateSeasonality_) return base;
    Time tau = seasonalPhase(t);
    Time effective = tau <= PiecewiseConstantHelper11::helper2().t().back() ? tau : 0.0;
    return base + PiecewiseConstantHelper11::helper2().y(effective);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::variance(const Time t) const {
    Real sig = direct(0, sigma_->params()[0]);
    Real kap = direct(0, kappa_->params()[0]);
    if (kap < QL_EPSILON)
        return sig * sig * t;
    else if (driftFreeState_)
        return sig * sig * (std::exp(2.0 * kap * t) - 1.0) / (2.0 * kap);
    else
        return sig * sig * (1.0 - std::exp(-2.0 * kap * t)) / (2.0 * kap);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::sigma(const Time u) const {
    Real sig = direct(0, sigma_->params()[0]);
    Real kap = direct(0, kappa_->params()[0]);
    if (driftFreeState_)
        return sig * std::exp(kap * u);
    else
        return sig;
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::sigmaParameter() const {
    return direct(0, sigma_->params()[0]);
}

inline Real CommoditySchwartzPiecewiseConstantParametrization::kappaParameter() const {
    return direct(0, kappa_->params()[0]);
}

inline const QuantLib::ext::shared_ptr<Parameter> CommoditySchwartzPiecewiseConstantParametrization::parameter(const Size i) const {
    QL_REQUIRE(i < numberOfParameters(), "parameter " << i << " does not exist, only have " << numberOfParameters());
    switch(i){
        case 0: return sigma_;
        case 1: return kappa_;
        case 2: return PiecewiseConstantHelper11::helper1().p();
        case 3: return PiecewiseConstantHelper11::helper2().p();
        default: QL_FAIL("parameter " << i << " does not exist, only have " << numberOfParameters());
    }
}

inline const Array& CommoditySchwartzPiecewiseConstantParametrization::parameterTimes(const Size i) const {
    QL_REQUIRE(i < numberOfParameters(), "parameter " << i << " does not exist");
    if (i == 3) return PiecewiseConstantHelper11::helper2().t();
    return PiecewiseConstantHelper11::helper1().t();
}

} // namespace QuantExt

#endif

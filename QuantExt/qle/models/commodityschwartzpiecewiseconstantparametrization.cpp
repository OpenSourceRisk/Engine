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

#include <ql/math/comparison.hpp>
#include <qle/models/piecewiseconstanthelper.hpp>
#include <qle/models/commodityschwartzpiecewiseconstantparametrization.hpp>

namespace QuantExt {

CommoditySchwartzPiecewiseConstantParametrization::CommoditySchwartzPiecewiseConstantParametrization(const Currency& currency, const std::string& name,
                                                                   const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                   const Handle<Quote>& fxSpotToday,
                                                                   const Real sigma, const Real kappa,
                                                                   const Array& aTimes, const Array& a, 
                                                                   const QuantLib::ext::shared_ptr<QuantLib::Constraint>& aConstraint,
                                                                   bool driftFreeState)
    : CommoditySchwartzParametrization(currency, name, priceCurve, fxSpotToday, driftFreeState),
      PiecewiseConstantHelper1(aTimes, aConstraint, false, true),
      sigma_(QuantLib::ext::make_shared<PseudoParameter>(1)), 
      kappa_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      cycleSeasonalityFactor_(QuantLib::ext::make_shared<PseudoParameter>(0)) {
    sigma_->setParam(0, inverse(0, sigma));
    kappa_->setParam(0, inverse(0, kappa));
    initialize(a);
}

CommoditySchwartzPiecewiseConstantParametrization::CommoditySchwartzPiecewiseConstantParametrization(const Currency& currency, const std::string& name,
                                                                   const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                   const Handle<Quote>& fxSpotToday,
                                                                   const Real sigma, const Real kappa,
                                                                   const Array& aTimes, const Array& a,
                                                                   const Array& sInitial,
                                                                   const QuantLib::ext::shared_ptr<QuantLib::Constraint>& aConstraint,
                                                                   bool driftFreeState)
    : CommoditySchwartzParametrization(currency, name, priceCurve, fxSpotToday, driftFreeState),
      PiecewiseConstantHelper1(aTimes, aConstraint, false, true),
      sigma_(QuantLib::ext::make_shared<PseudoParameter>(1)), 
      kappa_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      cycleSeasonalityFactor_(QuantLib::ext::make_shared<PseudoParameter>(sInitial.size())),
      extrapolate_(true) {
    QL_REQUIRE(n_ == 12 || n_ == 4,
               "CommoditySchwartzPiecewiseConstantParametrization: sInitial size " << n_
               << " not supported, only 12 (monthly) or 4 (quarterly)");
    sigma_->setParam(0, inverse(0, sigma));
    kappa_->setParam(0, inverse(0, kappa));
    for (Size k = 0; k < cycleSeasonalityFactor_->size(); ++k)
        cycleSeasonalityFactor_->setParam(k, sInitial[k]); 
    initialize(a);
}

Size CommoditySchwartzPiecewiseConstantParametrization::seasonalityIndex(Time t) const {
    Date d = lowerDate(t, priceCurve_->referenceDate(), priceCurve_->dayCounter());
    Size monthsPerBucket = 12 / cycleSeasonalityFactor_->size();
    return (static_cast<Size>(d.month()) - 1) / monthsPerBucket;
}

Real CommoditySchwartzPiecewiseConstantParametrization::VtT(Real t, Real T) {
    Real sig = sigmaParameter();
    Real kap = kappaParameter();
    if (fabs(kap) < QL_EPSILON)
        return sig * sig *  m(T) * m(T) * (T-t);
    else
        return sig * sig * m(T) * m(T) * (1.0 - std::exp(-2.0 * kap * (T-t))) / (2.0 * kap);
}

} // namespace QuantExt

/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

/*! \file fxhestonmodel.hpp
    \brief fx lv model
    \ingroup models
*/

#include <qle/models/fxhestonmodel.hpp>

#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>

using namespace QuantLib;

namespace QuantExt {

FxHestonModel::FxHestonModel(const QuantLib::ext::shared_ptr<FxHestonParametrization>& parametrization,
                             const IrModel::Measure measure, const Discretization disc)
    : parametrization_(parametrization), measure_(measure), disc_(disc) {
    QL_REQUIRE(parametrization != nullptr, "FxHestonModel: parametrization is null");
}

double FxHestonModel::volatility(const Time t, const Array& s) const {
    return s[1] > 0.0 ? std::sqrt(s[1])
                      : (disc_ == FxHestonModel::Discretization::Reflection ? Real(-std::sqrt(s[1])) : 0.0);
}

Array FxHestonModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw, const Real r_dom,
                                  const Real r_for, const bool enforceEuler) const {
    QL_REQUIRE(measure_ == IrModel::Measure::BA, "FxHestonModel::marginalStep(): only BA measure is supported");
    static Handle<YieldTermStructure> nullTs(ext::make_shared<FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
    auto effDisc = disc2ql(enforceEuler ? Discretization::PartialTruncation : disc_);
    HestonProcess p(nullTs, nullTs, parametrization_->fxSpotToday(), parametrization_->v0(),
                    parametrization_->kappa(t0), parametrization_->theta(t0), parametrization_->sigma(t0),
                    parametrization_->rho(t0), effDisc);
    // note: all schemes in HestonProcess add (r_dom-r_for) * dt as a drift, so we can externalize this component here
    auto res = p.evolve(t0, Array{std::exp(x0[0]), x0[1]}, dt, dw);
    res[0] = std::log(std::max(QL_EPSILON, res[0])) + dt * (r_dom - r_for);
    return res;
}

QuantLib::HestonProcess::Discretization FxHestonModel::disc2ql(const Discretization d) {
    static std::map<Discretization, QuantLib::HestonProcess::Discretization> m = {
        {FxHestonModel::Discretization::PartialTruncation, QuantLib::HestonProcess::Discretization::PartialTruncation},
        {FxHestonModel::Discretization::FullTruncation, QuantLib::HestonProcess::Discretization::FullTruncation},
        {FxHestonModel::Discretization::Reflection, QuantLib::HestonProcess::Discretization::Reflection},
        {FxHestonModel::Discretization::NonCentralChiSquareVariance,
         QuantLib::HestonProcess::Discretization::NonCentralChiSquareVariance},
        {FxHestonModel::Discretization::QuadraticExponential,
         QuantLib::HestonProcess::Discretization::QuadraticExponential},
        {FxHestonModel::Discretization::QuadraticExponentialMartingale,
         QuantLib::HestonProcess::Discretization::QuadraticExponentialMartingale},
        {FxHestonModel::Discretization::BroadieKayaExactSchemeLobatto,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeLobatto},
        {FxHestonModel::Discretization::BroadieKayaExactSchemeLaguerre,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeLaguerre},
        {FxHestonModel::Discretization::BroadieKayaExactSchemeTrapezoidal,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeTrapezoidal}};
    return m.at(d);
}

} // namespace QuantExt

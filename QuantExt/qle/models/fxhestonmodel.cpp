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
    arguments_.resize(parametrization_->numberOfParameters());
    for (Size i = 0; i < arguments_.size(); ++i)
        arguments_[i] = parametrization_->parameter(i);
}

Matrix FxHestonModel::diffusion(const Time t, const Array& s) const {
    QL_REQUIRE(s.size() == 2, "FxHestonModel::volatility(" << t << "," << s << "): state array of size 2 required.");
    Matrix res(2, 2);
    res(0, 0) = s[1] > 0.0 ? std::sqrt(s[1])
                           : (disc_ == FxHestonModel::Discretization::Reflection ? Real(-std::sqrt(s[1])) : 0.0);
    res(1, 1) = parametrization_->sigma(t) * res(0, 0);
    return res;
}

Array FxHestonModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw, const Real r_dom,
                                  const Real r_for, const bool enforceEuler) const {

    QL_REQUIRE(x0.size() == 2, "FxHestonModel::marginalStep(" << t0 << ", " << x0 << "," << dt << "," << dw << ","
                                                              << r_dom << "," << r_for << "," << std::boolalpha
                                                              << enforceEuler << "): x0 and dw must have size 2");

    /* dw[0] might be correlated with other brownians in the enclosing cam to represent a correlation between
       the log-spot of this heston instance and the log-spot of another heston component of the cam (or also other
       model component types). This works as expected as long as the underlying heston process uses the matrix

       | 1          0        |
       | rho   sqrt(1-rho^2) |

       to correlate  the two (indenepdent) input brownians. However, for some discretizations a different matrix
       is used, namely,

       | sqrt(1-rho^2)   rho |
       |      0          1   |

       and in these cases we need to apply a correction matrix C to the input dw, namely,

       | sqrt(1-rho^2)   rho | ^ (-1)   | 1          0        |
       |      0          1   |          | rho   sqrt(1-rho^2) |

       Note that C * C^T = I, i.e., the resulting brownians are independent again. C is hardcoded below. */

    Array dz;
    if (disc_ == Discretization::NonCentralChiSquareVariance || disc_ == Discretization::QuadraticExponential ||
        disc_ == Discretization::QuadraticExponentialMartingale) {
        Real r = parametrization_->rho(t0);
        Real s1r = std::sqrt(1.0 - r * r);
        dz = Matrix{{s1r, -r}, {r, s1r}} * dw;
    } else {
        dz = dw;
    }

    QL_REQUIRE(measure_ == IrModel::Measure::BA, "FxHestonModel::marginalStep(): only BA measure is supported");
    static Handle<YieldTermStructure> nullTs(ext::make_shared<FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
    auto effDisc = disc2ql(enforceEuler ? Discretization::PartialTruncation : disc_);
    HestonProcess p(nullTs, nullTs, parametrization_->fxSpotToday(), parametrization_->v0(),
                    parametrization_->kappa(t0), parametrization_->theta(t0), parametrization_->sigma(t0),
                    parametrization_->rho(t0), effDisc);
    // note: all schemes in HestonProcess add (r_dom-r_for) * dt as a drift, so we can externalize this component here
    auto res = p.evolve(t0, Array{std::exp(x0[0]), x0[1]}, dt, dz);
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
         QuantLib::HestonProcess::Discretization::QuadraticExponentialMartingale}/*,
        {FxHestonModel::Discretization::BroadieKayaExactSchemeLobatto,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeLobatto},
        {FxHestonModel::Discretization::BroadieKayaExactSchemeLaguerre,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeLaguerre},
        {FxHestonModel::Discretization::BroadieKayaExactSchemeTrapezoidal,
         QuantLib::HestonProcess::Discretization::BroadieKayaExactSchemeTrapezoidal}*/};
    return m.at(d);
}

void FxHestonModel::generateArguments() { parametrization_->updateParametrization(); }

Array FxHestonModel::initialValues() const {
    auto res = FxModel::initialValues();
    res[1] = parametrization_->v0();
    return res;
}

QuantLib::ext::shared_ptr<StochasticProcess> FxHestonModel::stateProcess() const {
    QL_FAIL("FxHestonModel::stateProcess() not yet implemented");
}

} // namespace QuantExt

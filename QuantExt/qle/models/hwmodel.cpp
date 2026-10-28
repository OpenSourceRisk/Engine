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

#include <qle/models/hwmodel.hpp>
#include <qle/processes/irhwstateprocess.hpp>

namespace QuantExt {

HwModel::HwModel(const QuantLib::ext::shared_ptr<IrHwParametrization>& parametrization, const Measure measure,
                 const Discretization discretization, const bool evaluateBankAccount)
    : parametrization_(parametrization), measure_(measure), discretization_(discretization),
      evaluateBankAccount_(evaluateBankAccount) {
    QL_REQUIRE(parametrization_ != nullptr, "HwModel: parametrization is null");
    stateProcess_ =
        QuantLib::ext::make_shared<IrHwStateProcess>(parametrization_, measure_, discretization_, evaluateBankAccount_);
    arguments_.resize(2);
    arguments_[0] = parametrization_->parameter(0);
    arguments_[1] = parametrization_->parameter(1);
    registerWith(parametrization_->termStructure());
}

QuantLib::Real HwModel::discountBond(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                     const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    if (QuantLib::close_enough(t, T))
        return 1.0;
    QL_REQUIRE(T >= t && t >= 0.0, "T(" << T << ") >= t(" << t << ") >= 0 required in HwModel::discountBond");
    QuantLib::Array gt = parametrization_->g(t, T);
    QuantLib::Matrix yt = parametrization_->y(t);

    Real dp = 0.0;
    for (Size i = 0; i < n(); ++i)
        dp += gt[i] * x[i];

    return (discountCurve.empty()
                ? parametrization_->termStructure()->discount(T) / parametrization_->termStructure()->discount(t)
                : discountCurve->discount(T) / discountCurve->discount(t)) *
           std::exp(-dp - 0.5 * QuantLib::DotProduct(gt, yt * gt));
}

Array HwModel::precomputeDiscountBondParameters(
    Time t, Time T, const Handle<YieldTermStructure>& discountCurve) const {
    // Discount ratio, constant exponent, then linear state coefficients.
    Array parameters(2 + n(), 0.0);
    parameters[0] = 1.0;
    if (QuantLib::close_enough(t, T))
        return parameters;
    QL_REQUIRE(T >= t && t >= 0.0,
               "T(" << T << ") >= t(" << t << ") >= 0 required in HwModel::precomputeDiscountBondParameters");
    const Array gt = parametrization_->g(t, T);
    const Matrix yt = parametrization_->y(t);
    const auto& curve = discountCurve.empty() ? parametrization_->termStructure() : discountCurve;
    parameters[0] = curve->discount(T) / curve->discount(t);
    parameters[1] = -0.5 * DotProduct(gt, yt * gt);
    for (Size i = 0; i < n(); ++i)
        parameters[2 + i] = gt[i];
    return parameters;
}

Real HwModel::discountBond(const Array& parameters, const Array& x) const {
    const Size dimension = n();
    QL_REQUIRE(parameters.size() == 2 + dimension,
               "HwModel::discountBond(): expected " << 2 + dimension << " precomputed parameters");
    QL_REQUIRE(x.size() >= dimension,
               "HwModel::discountBond(): expected a state of at least dimension " << dimension);
    Real dp = 0.0;
    for (Size i = 0; i < dimension; ++i)
        dp += parameters[2 + i] * x[i];
    return parameters[0] * std::exp(-dp + parameters[1]);
}

QuantLib::Real HwModel::numeraireRatio(const QuantLib::Time t, const QuantLib::Array& x,
                                       const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    QL_REQUIRE(measure_ == IrModel::Measure::BA, "HwModel::numeraire() supports BA measure only currently.");
    return std::exp(x[parametrization_->n()]) /
           (discountCurve.empty() ? parametrization_->termStructure()->discount(t) : discountCurve->discount(t));
}

QuantLib::Real HwModel::shortRate(const QuantLib::Time t, const QuantLib::Array& x,
                                  const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    return std::accumulate(x.begin(), std::next(x.begin(), n()), 0.0) +
           (discountCurve.empty() ? parametrization_->termStructure()->forwardRate(t, t, Compounding::Continuous)
                                  : discountCurve->forwardRate(t, t, Compounding::Continuous));
}

Array HwModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw) const {
    return stateProcess_->evolve(t0, x0, dt, dw);
}

void HwModel::generateArguments() {
    parametrization_->updateParametrization();
}

Size HwModel::n() const { return parametrization_->n(); }
Size HwModel::m() const { return parametrization_->m(); }
Size HwModel::n_aux() const { return evaluateBankAccount_ && measure_ == Measure::BA ? 1 : 0; }
Size HwModel::m_aux() const { return 0; }

void HwModel::calibrateVolatilitiesIterativeStatisticalWithRiskNeutralVolatility(
    const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
    const EndCriteria& endCriteria, const Constraint& constraint, const std::vector<Real>& weights) {
    for (Size i = 0; i < helpers.size(); ++i) {
        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
        calibrate(h, method, endCriteria, constraint, weights, MoveVolatilityRaw(i));
    }
    update();
}

} // namespace QuantExt

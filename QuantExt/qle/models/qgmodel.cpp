/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

#include <qle/models/qgmodel.hpp>
#include <qle/processes/irqgstateprocess.hpp>

namespace QuantExt {

QGModel::QGModel(const QuantLib::ext::shared_ptr<IrQGParametrization>& parametrization, const Measure measure,
                 const Discretization discretization, const bool evaluateBankAccount)
    : parametrization_(parametrization), measure_(measure), discretization_(discretization),
      evaluateBankAccount_(evaluateBankAccount) {
    QL_REQUIRE(parametrization_ != nullptr, "QGModel: parametrization is null");
    stateProcess_ =
        QuantLib::ext::make_shared<IrQGStateProcess>(parametrization_, measure_, discretization_, evaluateBankAccount_);
    arguments_.resize(6);
    arguments_[0] = parametrization_->parameter(0);
    arguments_[1] = parametrization_->parameter(1);
    arguments_[2] = parametrization_->parameter(2);
    arguments_[3] = parametrization_->parameter(3);
    arguments_[4] = parametrization_->parameter(4);
    arguments_[5] = parametrization_->parameter(5);
    registerWith(parametrization_->termStructure());
}

QuantLib::Real QGModel::discountBond(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                     const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    if (QuantLib::close_enough(t, T))
        return 1.0;
    QL_REQUIRE(T >= t && t >= 0.0, "T(" << T << ") >= t(" << t << ") >= 0 required in QGModel::discountBond");


    return 1.0;

}

QuantLib::Real QGModel::numeraire(const QuantLib::Time t, const QuantLib::Array& x,
                                  const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {
    QL_REQUIRE(measure_ == IrModel::Measure::BA, "QGModel::numeraire() supports BA measure only currently.");


    return 1.0;
}

QuantLib::Real QGModel::shortRate(const QuantLib::Time t, const QuantLib::Array& x,
                                  const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve) const {

    return 1.0;

}

Array QGModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw) const {
    return stateProcess_->evolve(t0, x0, dt, dw);
}

void QGModel::update() {
    parametrization_->update();
    notifyObservers();
}

void QGModel::generateArguments() { update(); }

Size QGModel::n() const { return parametrization_->n(); }
Size QGModel::m() const { return parametrization_->m(); }
Size QGModel::n_aux() const { return evaluateBankAccount_ && measure_ == Measure::BA ? n() : 0; }
Size QGModel::m_aux() const { return 0.0; }

// void QGModel::calibrateVolatilitiesIterativeStatisticalWithRiskNeutralVolatility(
//     const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
//     const EndCriteria& endCriteria, const Constraint& constraint, const std::vector<Real>& weights) {
//     for (Size i = 0; i < helpers.size(); ++i) {
//         std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
//         calibrate(h, method, endCriteria, constraint, weights, MoveVolatilityRaw(i));
//     }
//     update();
// }

ext::shared_ptr<IrModel> QGModel::clone() const {
    // do not flatten parametrization_
    auto tmp = ext::make_shared<QGModel>(*this);
    tmp->enableCache(false, {});
    return tmp;
}

} // namespace QuantExt

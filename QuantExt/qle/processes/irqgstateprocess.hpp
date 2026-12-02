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

/*! \file irqgstateprocess.hpp
    \brief ir qg model state process
    \ingroup processes
*/

#pragma once

#include <qle/models/qgmodel.hpp>

#include <ql/processes/eulerdiscretization.hpp>
#include <ql/stochasticprocess.hpp>
#include <ql/processes/pathindependentcache.hpp>

namespace QuantExt {
using namespace QuantLib;

//! Ir QG State Process
/*! \ingroup processes
 */
class IrQGStateProcess : public StochasticProcess {
public:
    IrQGStateProcess(const QuantLib::ext::shared_ptr<IrQGParametrization>& parametrization,
                     const IrModel::Measure measure,
                     const QGModel::Discretization discretization = QGModel::Discretization::Euler,
                     const bool evaluateBankAccount = true)
        : StochasticProcess(discretization == QGModel::Discretization::Euler
                                ? QuantLib::ext::make_shared<EulerDiscretization>()
                                : nullptr),
          parametrization_(parametrization), measure_(measure), discretization_(discretization),
          evaluateBankAccount_(evaluateBankAccount) {
        QL_REQUIRE(measure_ == IrModel::Measure::BA, "IrQGStateProcess only supports measure BA");
        QL_REQUIRE(discretization_ == QGModel::Discretization::Euler,
                   "IrHwStateProcess only supports dicsretization Euler");
    }
    Size size() const override {
        return parametrization_->n() + 1 + (evaluateBankAccount_ && measure_ == IrModel::Measure::BA ? 1 : 0);
    }
    Size factors() const override { return parametrization_->m() + 1; }
    Array initialValues() const override;
    Array drift(Time t, const Array& s) const override;
    Matrix diffusion(Time t, const Array& s) const override;
    void resetCache(const Size timeSteps) const override;

private:
    QuantLib::ext::shared_ptr<IrQGParametrization> parametrization_;
    IrModel::Measure measure_;
    QGModel::Discretization discretization_;
    bool evaluateBankAccount_;

    mutable PathIndependentCache<Array> kappaCache_;
    mutable PathIndependentCache<Matrix> gammaCache_;
    mutable PathIndependentCache<Matrix> diffusionCache_;
};

} // namespace QuantExt

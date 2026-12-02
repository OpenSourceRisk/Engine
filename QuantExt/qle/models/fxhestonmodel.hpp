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
    \brief fx heston model
    \ingroup models
*/

#pragma once

#include <qle/models/fxhestonparametrization.hpp>
#include <qle/models/fxmodel.hpp>

#include <ql/processes/hestonprocess.hpp>

namespace QuantExt {
using namespace QuantLib;

class FxHestonModel : public FxModel {
public:
    enum class Discretization {
        PartialTruncation,
        FullTruncation,
        Reflection,
        NonCentralChiSquareVariance,
        QuadraticExponential,
        QuadraticExponentialMartingale
        /* we do not support the latter 3 for now because they require m = 3
           and that needs more thoughts on the correction matrix in marginalStep()
        BroadieKayaExactSchemeLobatto,
        BroadieKayaExactSchemeLaguerre,
        BroadieKayaExactSchemeTrapezoidal */
    };

    static QuantLib::HestonProcess::Discretization disc2ql(const Discretization d);

    explicit FxHestonModel(const QuantLib::ext::shared_ptr<FxHestonParametrization>& parametrization,
                           const IrModel::Measure measure = IrModel::Measure::BA,
                           const Discretization disc = Discretization::QuadraticExponentialMartingale);

    QuantLib::ext::shared_ptr<Parametrization> parametrizationBase() const override { return parametrization_; }

    IrModel::Measure measure() const override { return measure_; }

    Handle<Quote> fxSpotToday() const override { return parametrization_->fxSpotToday(); }
    Size n() const override { return 2; }
    Size m() const override { return 2; }
    Size n_aux() const override { return 0; }
    Size m_aux() const override { return 0; }

    Array initialValues() const override;
    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess() const override;
    Matrix diffusion(const Time t, const Array& s) const override;

    Array marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw, const Real r_dom,
                       const Real r_for, const bool enforceEuler = false) const override;

    const QuantLib::ext::shared_ptr<FxHestonParametrization>& parametrization() const { return parametrization_; }


private:
    void generateArguments() override;
    QuantLib::ext::shared_ptr<FxHestonParametrization> parametrization_;
    IrModel::Measure measure_;
    Discretization disc_;
};

} // namespace QuantExt

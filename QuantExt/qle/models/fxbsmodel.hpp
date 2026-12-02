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

/*! \file fxbsmodel.hpp
    \brief fx black scholes model
    \ingroup models
*/

#pragma once

#include <qle/models/fxbsparametrization.hpp>
#include <qle/models/fxmodel.hpp>

namespace QuantExt {

class FxBsModel : public FxModel {
public:
    enum class Discretization { Euler, Exact, ExactGlobal };
    explicit FxBsModel(const QuantLib::ext::shared_ptr<FxBsParametrization>& parametrization,
                       const IrModel::Measure measure = IrModel::Measure::BA);

    QuantLib::ext::shared_ptr<Parametrization> parametrizationBase() const override { return parametrization_; }

    IrModel::Measure measure() const override { return measure_; }

    Handle<Quote> fxSpotToday() const override { return parametrization_->fxSpotToday(); }
    Size n() const override { return 1; }
    Size m() const override { return 1; }
    Size n_aux() const override { return 0; }
    Size m_aux() const override { return 0; }

    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess() const override;

    Matrix diffusion(const Time t, const Array& s) const override;

    Array marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw, const Real r_dom,
                       const Real r_for, const bool enforceEuler = false) const override;

    /*! linked calibrated model interface */
    void generateArguments() override;

    const QuantLib::ext::shared_ptr<FxBsParametrization>& parametrization() const { return parametrization_; }

    void calibrateVolatilitiesIterative(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers,
                                        OptimizationMethod& method, const EndCriteria& endCriteria,
                                        const Constraint& constraint, const std::vector<Real>& weights);
    void calibrateVolatilitiesGlobal(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers,
                                     OptimizationMethod& method, const EndCriteria& endCriteria,
                                     const Constraint& constraint, const std::vector<Real>& weights);
    std::vector<bool> MoveVolatility(const Size i);

private:
    QuantLib::ext::shared_ptr<FxBsParametrization> parametrization_;
    IrModel::Measure measure_;
};

inline FxBsModel::FxBsModel(const QuantLib::ext::shared_ptr<FxBsParametrization>& parametrization,
                            const IrModel::Measure measure)
    : parametrization_(parametrization), measure_(measure) {
    QL_REQUIRE(parametrization != nullptr, "FxBsModel: parametrization is null");
    arguments_.resize(1);
    arguments_[0] = parametrization_->parameter(0);
}

inline QuantLib::ext::shared_ptr<StochasticProcess> FxBsModel::stateProcess() const {
    QL_FAIL("FxBsModel: state process not yet implemented.");
}

inline Matrix FxBsModel::diffusion(const Time t, const Array&) const {
    return Matrix(1, 1, parametrization_->sigma(t));
}

inline Array FxBsModel::marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw, const Real r_dom,
                                     const Real r_for, const bool enforceEuler) const {
    QL_REQUIRE(measure_ == IrModel::Measure::BA, "FxBsModel::marginalStep(): only BA measure is supported");
    Real sigma = parametrization_->sigma(t0);
    return x0 + (r_dom - r_for - 0.5 * sigma * sigma) * dt + sigma * std::sqrt(dt) * dw[0];
}

inline void FxBsModel::generateArguments() {
    parametrization_->updateParametrization();
}

inline void FxBsModel::calibrateVolatilitiesIterative(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers,
                                        OptimizationMethod& method, const EndCriteria& endCriteria,
                                        const Constraint& constraint, const std::vector<Real>& weights) {
    for (Size i = 0; i < helpers.size(); ++i) {
        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
        calibrate(h, method, endCriteria, constraint, weights, MoveVolatility(i));
    }
}

inline void FxBsModel::calibrateVolatilitiesGlobal(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers,
                                        OptimizationMethod& method, const EndCriteria& endCriteria,
                                        const Constraint& constraint, const std::vector<Real>& weights) {
    calibrate(helpers, method, endCriteria, constraint, weights);
}

inline std::vector<bool> FxBsModel::MoveVolatility(const Size i) {
    QL_REQUIRE(i < parametrization_->parameter(0)->size(),
               "volatility index (" << i << ") out of range 0..." << parametrization_->parameter(0)->size() - 1);
    std::vector<bool> res(parametrization_->parameter(0)->size(), true);
    res[i] = false;
    return res;
}

} // namespace QuantExt

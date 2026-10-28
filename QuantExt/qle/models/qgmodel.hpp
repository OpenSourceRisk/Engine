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

/*! \file qgmodel.hpp
    \brief qg n Factor model class
    \ingroup models
*/

#pragma once

#include <qle/models/irmodel.hpp>
#include <qle/models/irmodelcalibrationinfo.hpp>
#include <qle/models/qgparametrization.hpp>

#include <ql/math/comparison.hpp>

namespace QuantExt {

class QGModel : public IrModel {
public:
    enum class Discretization { Euler };

    // tStepSize is used to discretize functions a, A, B, C entering discount bond calculation
    QGModel(const QuantLib::ext::shared_ptr<IrQGParametrization>& parametrization, const Measure measure = Measure::BA,
            const Discretization discretization = Discretization::Euler, const bool evaluateBankAccount = true,
            const Real tStepSize = 0.04, const Real odeEps = 1e-6, Real odeH1 = 1e-4, Real odeHMin = 0.0);

    // observer and linked calibrated model interface
    void generateArguments() override;

    // IrModel interface

    Measure measure() const override { return measure_; }
    Discretization discretization() const { return discretization_; }

    QuantLib::ext::shared_ptr<Parametrization> parametrizationBase() const override { return parametrization_; }

    Handle<YieldTermStructure> termStructure() const override { return parametrization_->termStructure(); }

    Size n() const override;
    Size m() const override;
    Size n_aux() const override;
    Size m_aux() const override;

    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess() const override { return stateProcess_; }

    QuantLib::Real discountBond(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve =
                                    Handle<YieldTermStructure>()) const override;

    bool supportsDiscountBondPrecomputation() const override { return true; }
    Array precomputeDiscountBondParameters(
        Time t, Time T, const Handle<YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const override;
    Real discountBond(const Array& parameters, const Array& x) const override;

    QuantLib::Real numeraireRatio(const QuantLib::Time t, const QuantLib::Array& x,
                                  const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve =
                                      Handle<YieldTermStructure>()) const override;

    QuantLib::Real shortRate(const QuantLib::Time t, const QuantLib::Array& x,
                             const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve =
                                 Handle<YieldTermStructure>()) const override;

    Array marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw) const override;

    // QGModel specific methods

    const QuantLib::ext::shared_ptr<IrQGParametrization> parametrization() const { return parametrization_; }

    /*! calibrate volatilities to a sequence of ir options with expiry times equal to step times in the parametrization
        and following the procedure in HwPiecewiseStatisticalParametrization */
    void calibrateVolatilitiesIterativeStatisticalWithRiskNeutralVolatility(
        const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
        const EndCriteria& endCriteria, const Constraint& constraint = {}, const std::vector<Real>& weights = {});

    /*! same as before but using a global calibration for the option strip */
    void calibrateVolatilitiesGlobalStatisticalWithRiskNeutralVolatility(
        const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
        const EndCriteria& endCriteria, const Constraint& constraint = {}, const std::vector<Real>& weights = {});

    /*! calibration constraints, these can be used directly, or through the customized calibrate methods above */
    std::vector<bool> MoveVolatilityRaw(const Size i);
    std::vector<bool> MoveVolatilityRaw(const Size i, const Size j);

    //! set info on how the model was calibrated
    void setCalibrationInfo(const QGCalibrationInfo& calibrationInfo) { calibrationInfo_ = calibrationInfo; }

    //! get info on how the model was calibrated */
    const QGCalibrationInfo& getCalibrationInfo() const { return calibrationInfo_; }

    Matrix C(const Real t, const Real T) const;
    Array B(const Real t, const Real T) const;
    Real A(const Real t, const Real T) const;
    Real a(const Real t) const;
    Real integral_a(const Real t) const;

    Real tStepSize() const { return tStepSize_; }
    Real odeEps() const { return odeEps_; }
    Real odeH1() const { return odeH1_; }
    Real odeHMin() const { return odeHMin_; }

private:
    Real C(const Real t, const Real T, const Size i, const Size j) const;
    Real B(const Real t, const Real T, const Size i) const;

    Size index(const Size i, const Size j) const;

    void extendFunctions(const Real T) const;

    Real interpolate(const std::vector<std::vector<std::vector<Real>>>& v, const Real t, const Real T, const Size i,
                     const Size j = Null<Size>()) const;
    Real interpolate(const std::vector<std::vector<Real>>& v, const Real t, const Real T) const;
    Real interpolate(const std::vector<Real>& v, const Real t) const;

    std::tuple<Size, Size, Real> getInterpolationWeights(const Real t) const;

    void initabc() const;

    QuantLib::ext::shared_ptr<IrQGParametrization> parametrization_;
    Measure measure_;
    Discretization discretization_;
    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess_;
    bool evaluateBankAccount_;
    Real tStepSize_;
    Real odeEps_;
    Real odeH1_;
    Real odeHMin_;
    QGCalibrationInfo calibrationInfo_;

    // discretization grid for functions A_, B_, C_ and a_
    mutable std::vector<Real> abcGrid_;
    // C_{i,j}(t,T), B_i(t,T), A(t,T), i,j = 1, ..., n + 1
    // the vector indices correspond to T, t, index(i,j) (in this order)
    // where T, t are taken from abcGrid_
    mutable std::vector<std::vector<std::vector<Real>>> C_;
    mutable std::vector<std::vector<std::vector<Real>>> B_;
    // the vector indices correspond to T, t
    mutable std::vector<std::vector<Real>> A_;
    // the vector index corresponds to t
    mutable std::vector<Real> a_;
    mutable std::vector<Real> int_a_;

    // helper for index()
    std::vector<Size> indexOffset_;
    std::vector<std::pair<Size, Size>> inverseIndices_;
    Size numberOf2dIndices_;
};

} // namespace QuantExt

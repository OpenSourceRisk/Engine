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

/*! \file irmodel.hpp
    \brief ir model base class
    \ingroup models
*/

#pragma once

#include <ql/math/array.hpp>
#include <ql/stochasticprocess.hpp>
#include <qle/models/linkablecalibratedmodel.hpp>
#include <qle/models/parametrization.hpp>

namespace QuantExt {

class IrModel : public LinkableCalibratedModel {
public:
    enum class Measure { LGM, BA };

    /*! measure under which the model is operated */
    virtual Measure measure() const = 0;

    /*! parametrization (as base class) */
    virtual QuantLib::ext::shared_ptr<Parametrization> parametrizationBase() const = 0;

    /*! yield term structure to which the IrModel is (initially) calibrated */
    virtual Handle<YieldTermStructure> termStructure() const = 0;

    /*! dimension of model state, excluding auxiliary states */
    virtual Size n() const = 0;

    /*! number of Brownians to evolve the state */
    virtual Size m() const = 0;

    /*! (effective) dimension of auxiliary state, typically to evaluate the numeraire in the BA-measure */
    virtual Size n_aux() const = 0;

    /*! (effective) number of Brownians required to evolve the auxiliary state, typcially for exact discretization
     * schemes */
    virtual Size m_aux() const = 0;

    /*! get initial value of state */
    virtual Array initialValues() const { return Array(n() + n_aux(), 0.0); }

    /*! get diffusion matrix, this is of size (n + n_aux) x (m + m_aux) */
    virtual Matrix diffusion(const QuantLib::Time t, const QuantLib::Array& x) const;

    /*! state process, this has n() + n_aux() state and m() + m_aux() factors;
        subclasses must implement, but may QL_FAIL if not yet supported */
    virtual QuantLib::ext::shared_ptr<StochasticProcess> stateProcess() const = 0;

    /*! discount bond depending on state (of dimension n()) */
    virtual QuantLib::Real discountBond(
        const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const = 0;

    virtual bool supportsDiscountBondPrecomputation() const { return false; }

    /*! State-independent discount bond parameters, opaque to callers. Recompute after model or curve updates. */
    virtual QuantLib::Array precomputeDiscountBondParameters(
        const QuantLib::Time t, const QuantLib::Time T,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const {
        QL_FAIL("IrModel::precomputeDiscountBondParameters(): not supported by this model");
    }

    /*! Evaluate using parameters from this model's precomputeDiscountBondParameters() and a state of dimension >= n(). */
    virtual QuantLib::Real discountBond(const QuantLib::Array& parameters, const QuantLib::Array& x) const {
        QL_FAIL("IrModel::discountBond(parameters, x): not supported by this model");
    }

    /*! numeraire ratio N(t) / N(0) depending on state (including aux state) of dimension n() + n_aux() */
    virtual QuantLib::Real numeraireRatio(
        const QuantLib::Time t, const QuantLib::Array& x,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const = 0;

    /*! short rate at t */
    virtual QuantLib::Real shortRate(
        const QuantLib::Time t, const QuantLib::Array& x,
        const QuantLib::Handle<QuantLib::YieldTermStructure>& discountCurve = Handle<YieldTermStructure>()) const = 0;

    /*! perform an Euler step */
    virtual Array marginalStep(const Time t0, const Array& x0, const Time dt, const Array& dw) const = 0;
};

// definitions

inline Matrix IrModel::diffusion(const QuantLib::Time t, const QuantLib::Array& x) const {
    return stateProcess()->diffusion(t, x);
}

} // namespace QuantExt

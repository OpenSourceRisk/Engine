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

/*! \file hwparametrization.hpp
    \brief Hull White n factor parametrization
    \ingroup models
*/

#pragma once

#include <qle/models/parametrization.hpp>
#include <ql/handle.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/math/array.hpp>
#include <ql/math/matrix.hpp>

namespace QuantExt {

//! HW nF Parametrization with m driving Brownian motions
/*! \ingroup models
 */
template <class TS> class HwParametrization : public Parametrization {
public:
    HwParametrization(const QuantLib::Size n, const QuantLib::Size m, const QuantLib::Currency& currency,
                      const QuantLib::Handle<TS>& termStructure,
                      const std::string& name = std::string());

    /*! sigma_x, 1.12, this is a m x n matrix */
    virtual QuantLib::Matrix sigma_x(const QuantLib::Time t) const = 0;
    /* kappa(t), this is an n-array representing the diag matrix in 1.8 */
    virtual QuantLib::Array kappa(const QuantLib::Time t) const = 0;

    /* h(t), 1.10, this is an n vector */
    virtual QuantLib::Array h(const QuantLib::Time t) const = 0;

    /*! y(t), 1.19, this is an n x n matrix */
    virtual QuantLib::Matrix y(const QuantLib::Time t) const = 0;
    /*! g(t,T), 1.21, this is an n vector */
    virtual QuantLib::Array g(const QuantLib::Time t, const QuantLib::Time T) const = 0;

    /*! g(t) from 1.12, i.e. g(t) = sigma_x(t) H^{-1}(t), this is an m x n matrix */
    virtual QuantLib::Matrix g(const QuantLib::Time t) const;

    /*! the underlying term structure */
    const QuantLib::Handle<TS> termStructure() const { return termStructure_; }

    /*! we have 2 parameters sigma, kappa */
    QuantLib::Size numberOfParameters() const override { return 2; }

    QuantLib::Size n() const { return n_; }
    QuantLib::Size m() const { return m_; }

    void updateParametrization() const override;

protected:
    QuantLib::Size n_, m_;

private:
    QuantLib::Handle<TS> termStructure_;
};

// implementation

template <class TS>
HwParametrization<TS>::HwParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                         const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                                         const std::string& name)
    : Parametrization(currency, name.empty() ? currency.code() : name), n_(n), m_(m), termStructure_(termStructure) {}

template <class TS> void HwParametrization<TS>::updateParametrization() const { Parametrization::updateParametrization(); }

template <class TS> QuantLib::Matrix HwParametrization<TS>::g(const QuantLib::Time t) const {
    Matrix res(m(), n(), 0.0);
    Matrix sigma0 = sigma_x(t);
    Array h0 = h(t);
    for (QuantLib::Size i = 0; i < m(); ++i) {
        for (QuantLib::Size j = 0; j < n(); ++j) {
            res(i,j) = sigma0(i, j) / h0[j];
        }
    }
    return res;
}

// typedef

typedef HwParametrization<YieldTermStructure> IrHwParametrization;

} // namespace QuantExt

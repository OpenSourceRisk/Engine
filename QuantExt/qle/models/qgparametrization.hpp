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

/*! \file qgparametrization.hpp
    \brief qG n factor parametrization
    \ingroup models
*/

#pragma once

#include <ql/handle.hpp>
#include <ql/math/array.hpp>
#include <ql/math/matrix.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <qle/models/parametrization.hpp>

namespace QuantExt {

//! HW nF Parametrization with m driving Brownian motions
/*! \ingroup models
 */
template <class TS> class qGParametrization : public Parametrization {
public:
    qGParametrization(const QuantLib::Size n, const QuantLib::Size m, const QuantLib::Currency& currency,
                      const QuantLib::Handle<TS>& termStructure, const std::string& name = std::string());

    /*! sigma_x, 1.12, this is a m x n matrix */
    virtual QuantLib::Matrix sigma_x(const QuantLib::Time t) const = 0;

    /* kappa(t), this is an n-array representing the diag matrix in 1.8 */
    virtual QuantLib::Array kappa(const QuantLib::Time t) const = 0;

    /*! sigma1, vol of additional "vol" state */
    virtual QuantLib::Matrix sigma_x(const QuantLib::Time t) const = 0;

    /* kappa1, reversion of additional "vol" state */
    virtual QuantLib::Array kappa1(const QuantLib::Time t) const = 0;

    /* eta */
    virtual QuantLib::Real eta() const = 0;

    /* omega */
    virtual QuantLib::Real omega() const = 0;

    /* h(t), 1.10, this is an n vector */
    virtual QuantLib::Array h(const QuantLib::Time t) const = 0;

    /*! g(t) from 1.12, i.e. g(t) = sigma_x(t) H^{-1}(t), this is an m x n matrix */
    virtual QuantLib::Matrix g(const QuantLib::Time t) const;

    /*! gamma(t), this is an (n+1) x (n+1) matrix */
    virtual QuantLib::Matrix gamma(const QuantLib::TIme t) const;

    /*! the underlying term structure */
    const QuantLib::Handle<TS> termStructure() const { return termStructure_; }

    /*! we have 6 parameters sigma, kappa, sigma1, kappa1, eta, omega */
    QuantLib::Size numberOfParameters() const override { return 6; }

    QuantLib::Size n() const { return n_; }
    QuantLib::Size m() const { return m_; }

    void update() const override;

protected:
    QuantLib::Size n_, m_;

private:
    const QuantLib::Handle<TS> termStructure_;
};

// implementation

template <class TS>
qGwParametrization<TS>::qGParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                          const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                                          const std::string& name)
    : Parametrization(currency, name.empty() ? currency.code() : name), n_(n), m_(m), termStructure_(termStructure) {}

template <class TS> void qGParametrization<TS>::update() const { Parametrization::update(); }

template <class TS> QuantLib::Matrix qGParametrization<TS>::g(const QuantLib::Time t) const {
    Matrix res(m(), n(), 0.0);
    Matrix sigma0 = sigma_x(t);
    Array h0 = h(t);
    for (QuantLib::Size i = 0; i < m(); ++i) {
        for (QuantLib::Size j = 0; j < n(); ++j) {
            res(i, j) = sigma0(i, j) / h0[j];
        }
    }
    return res;
}

template <class TS> QuantLib::Matrix qGConstantParametrization<TS>::gamma(const QuantLib::Time t) const {
    Matrix res(this->n_ + 1, this->n_ + 1);
    Matrix tmp = eta() * omega() * h(t) * transpose(h(t));
    Array tmp0 = 0.5 * eta() * std::sqrt(1.0 - omega() * omega()) * h(t);
    for (Size i = 0; i < this->n_; ++i)
        for (Size j = 0; j < this->n_; ++j)
            res(i, j) = tmp(i, j);
    for (Size i = 0; i < this_->n_; ++i)
        res(i, this->n_) = res(this->n_, i) = tmp0(i);
    return res;
}

// typedef

typedef qGParametrization<YieldTermStructure> IrqGParametrization;

} // namespace QuantExt

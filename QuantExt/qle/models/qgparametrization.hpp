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
    \brief QG n factor parametrization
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
template <class TS> class QGParametrization : public Parametrization {
public:
    QGParametrization(const QuantLib::Size n, const QuantLib::Size m, const QuantLib::Currency& currency,
                      const QuantLib::Handle<TS>& termStructure, const std::string& name = std::string());

    /*! sigma, 1.5, this is (m+1) x (n+1) matrix with an m x n block and a 1 x 1 block */
    virtual QuantLib::Matrix sigma(const QuantLib::Time t) const = 0;

    /* kappa(t), this is an (n+1)-vector representing the diag matrix in 1.6 */
    virtual QuantLib::Array kappa(const QuantLib::Time t) const = 0;

    /* eta, 1.9 */
    virtual QuantLib::Real eta() const = 0;

    /* omega, 1.9 */
    virtual QuantLib::Real omega() const = 0;

    /* h(t), 1.3, 1.4, this is an (n+1)-vector */
    virtual QuantLib::Array h(const QuantLib::Time t) const = 0;

    /*! g(t) from 1.1, i.e. g(t) = sigma(t) H^{-1}(t), this is an (m+1) x (n+1) matrix with blocks m x n, 1 x 1 */
    virtual QuantLib::Matrix g(const QuantLib::Time t) const;

    /*! gamma(t), this is an (n + 1) x (n + 1) matrix */
    virtual QuantLib::Matrix gamma(const QuantLib::Time t) const;

    /*! the underlying term structure */
    const QuantLib::Handle<TS> termStructure() const { return termStructure_; }

    /*! we have 6 parameters sigma, kappa, eta, omega */
    QuantLib::Size numberOfParameters() const override { return 4; }

    QuantLib::Size n() const { return n_; }
    QuantLib::Size m() const { return m_; }

    void update() const override;

protected:
    QuantLib::Size n_, m_;

private:
    QuantLib::Handle<TS> termStructure_;
};

// implementation

template <class TS>
QGParametrization<TS>::QGParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                         const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                                         const std::string& name)
    : Parametrization(currency, name.empty() ? currency.code() : name), n_(n), m_(m), termStructure_(termStructure) {}

template <class TS> void QGParametrization<TS>::update() const { Parametrization::update(); }

template <class TS> QuantLib::Matrix QGParametrization<TS>::g(const QuantLib::Time t) const {
    Matrix res(m() + 1, n() + 1, 0.0);
    Matrix sigma0 = sigma(t);
    Array h0 = h(t);
    for (QuantLib::Size i = 0; i < m() + 1; ++i) {
        for (QuantLib::Size j = 0; j < n() + 1; ++j) {
            res(i, j) = sigma0(i, j) / h0[j];
        }
    }
    return res;
}

template <class TS> QuantLib::Matrix QGParametrization<TS>::gamma(const QuantLib::Time t) const {
    Matrix res(this->n_ + 1, this->n_ + 1);
    Matrix tmp = eta() * omega() * outerProduct(h(t), h(t));
    Array tmp0 = 0.5 * eta() * std::sqrt(1.0 - omega() * omega()) * h(t);
    for (Size i = 0; i < this->n_; ++i)
        for (Size j = 0; j < this->n_; ++j)
            res(i, j) = tmp(i, j);
    for (Size i = 0; i < this->n_ + 1; ++i)
        res(i, this->n_ + 1) = res(this->n_ + 1, i) = tmp0[i];
    return res;
}

// typedef

typedef QGParametrization<YieldTermStructure> IrQGParametrization;

} // namespace QuantExt

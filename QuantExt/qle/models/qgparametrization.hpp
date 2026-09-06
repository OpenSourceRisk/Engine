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

//! QG nF Parametrization with m driving Brownian motions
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
    virtual QuantLib::Real eta(const QuantLib::Time t) const = 0;

    /* omega, 1.9 */
    virtual QuantLib::Real omega(const QuantLib::Time t) const = 0;

    /* h(t), 1.3, 1.4, this is an (n+1)-vector */
    virtual QuantLib::Array h(const QuantLib::Time t) const = 0;

    /*! gamma(t), this is an (n + 1) x (n + 1) matrix derived from eta, omega */
    virtual QuantLib::Matrix gamma(const QuantLib::Time t) const;

    /*! sigma1, this is the lower 1 x 1 block in sigma */
    QuantLib::Real sigma1(const QuantLib::Time t) const;

    /*! kappa1, this is the last component of kappa */
    QuantLib::Real kappa1(const QuantLib::Time t) const;

    /*! the underlying term structure */
    const QuantLib::Handle<TS> termStructure() const { return termStructure_; }

    /*! we have 4 parameters sigma, kappa, eta, omega */
    QuantLib::Size numberOfParameters() const override { return 4; }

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
QGParametrization<TS>::QGParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                         const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                                         const std::string& name)
    : Parametrization(currency, name.empty() ? currency.code() : name), n_(n), m_(m), termStructure_(termStructure) {}

template <class TS> void QGParametrization<TS>::updateParametrization() const { Parametrization::updateParametrization(); }

template <class TS> QuantLib::Matrix QGParametrization<TS>::gamma(const QuantLib::Time t) const {
    Matrix res(this->n_ + 1, this->n_ + 1);
    for (Size i = 0; i < this->n_; ++i)
        for (Size j = 0; j < this->n_; ++j)
            res(i, j) = eta(t) * omega(t);
    for (Size i = 0; i < this->n_; ++i)
        res(i, this->n_) = res(this->n_, i) = 0.5 * eta(t) * std::sqrt(1.0 - omega(t) * omega(t));
    res(this->n_, this->n_) = 0.0;
    return res;
}

template <class TS> QuantLib::Real QGParametrization<TS>::sigma1(const QuantLib::Time t) const {
    return sigma(t)(this->n_, this->n_);
}

template <class TS> QuantLib::Real QGParametrization<TS>::kappa1(const QuantLib::Time t) const {
    return kappa(t)[this->n_];
}

// typedef

typedef QGParametrization<YieldTermStructure> IrQGParametrization;

} // namespace QuantExt

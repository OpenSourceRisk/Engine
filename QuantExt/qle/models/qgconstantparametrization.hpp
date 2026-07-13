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

/*! \file qgconstantparametrization.hpp
    \brief QG n factor parametrization with constant reversion and vol
    \ingroup models
*/

#pragma once

#include <qle/models/qgparametrization.hpp>

namespace QuantExt {

//! QG nF Parametrization with m driving Brownian motions and constant reversion, vol
/*! \ingroup models
 */
template <class TS> class QGConstantParametrization : public QGParametrization<TS> {
public:
    QGConstantParametrization(const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                              const QuantLib::Matrix& sigma, const QuantLib::Array& kappa, const QuantLib::Real sigma1,
                              const QuantLib::Real kappa1, const QuantLib::Real eta, const QuantLib::Real omega,
                              const std::string& name = std::string());

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    QuantLib::Matrix sigma_x(const QuantLib::Time t) const override;
    QuantLib::Array kappa(const QuantLib::Time t) const override;
    QuantLib::Real sigma1(const QuantLib::Time t) const override;
    QuantLib::Real kappa1(const QuantLib::Time t) const override;
    QuantLib::Real eta() const override;
    QuantLib::Real omega() const override;

    QuantLib::Array h(const QuantLib::Time t) const override;

private:
    static constexpr QuantLib::Real zeroKappaCutoff_ = 1.0E-6;

    QuantLib::Size sigmaIndex(const QuantLib::Size i, const QuantLib::Size j) const;
    double sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const;
    double kappaComp(const QuantLib::Size i) const;

    QuantLib::ext::shared_ptr<PseudoParameter> sigma_, kappa_;
    QuantLib::ext::shared_ptr<PseudoParameter> sigma1_, kappa1_;
    QuantLib::ext::shared_ptr<PseudoParameter> eta_, omega_;
};

// implementation

template <class TS>
QGConstantParametrization<TS>::QGConstantParametrization(const QuantLib::Currency& currency,
                                                         const QuantLib::Handle<TS>& termStructure,
                                                         const QuantLib::Matrix& sigma, const QuantLib::Array& kappa,
                                                         const QuantLib::Real eta, const QuantLib::Real omega,
                                                         const std::string& name)
    : QGParametrization<TS>(kappa.size(), sigma.rows(), currency, termStructure, name.empty() ? currency.code() : name),
      sigma_(QuantLib::ext::make_shared<PseudoParameter>(this->n_ * this->m_)),
      kappa_(QuantLib::ext::make_shared<PseudoParameter>(this->n_)),
      sigma1_(QuantLib::ext::make_shared<PseudoParameter>(1)), kappa1_(QuantLib::ext::make_shared<PseudoParameter>(1)),
      eta_(QuantLib::ext::make_shared<PseudoParameter>(1)), omega_(QuantLib::ext::make_shared<PseudoParameter>(1)) {

    QL_REQUIRE(sigma.columns() == kappa.size(), "QGConstantParametrization: sigma ("
                                                    << sigma.rows() << "x" << sigma.columns()
                                                    << ") not consistent with kappa (" << kappa.size() << ")");

    for (Size i = 0; i < sigma.rows(); ++i)
        for (Size j = 0; j < sigma.columns(); ++j)
            sigma_->setParam(sigmaIndex(i, j), sigma(i, j));

    for (Size i = 0; i < kappa.size(); ++i)
        kappa_->setParam(i, kappa[i]);

    sigma1_->setParam(0, sigma1);
    kappa1_->setParam(0, kappa1);
    eta_->setParam(0, eta);
    omega_->setParam(0, omega);
}

template <class TS>
QuantLib::Size QGConstantParametrization<TS>::sigmaIndex(const QuantLib::Size i, const QuantLib::Size j) const {
    return i * this->n_ + j;
}

template <class TS>
double QGConstantParametrization<TS>::sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const {
    return sigma_->params()[sigmaIndex(i, j)];
}

template <class TS> double QGConstantParametrization<TS>::kappaComp(const QuantLib::Size i) const {
    return kappa_->params()[i];
}

template <class TS> QuantLib::Matrix QGConstantParametrization<TS>::sigma_x(const QuantLib::Time t) const {
    Matrix res(this->m_, this->n_);
    for (Size i = 0; i < this->m_; ++i)
        for (Size j = 0; j < this->n_; ++j)
            res(i, j) = sigmaComp(i, j);
    return res;
}

template <class TS> QuantLib::Array QGConstantParametrization<TS>::kappa(const QuantLib::Time t) const {
    Array res(this->n_);
    for (Size i = 0; i < this->n_; ++i)
        res[i] = kappaComp(i);
    return res;
}

template <class TS> QuantLib::Real QGConstantParametrization<TS>::sigma1(const QuantLib::Time t) const {
    return sigma1_->params()[0]);
}

template <class TS> QuantLib::Real QGConstantParametrization<TS>::kappa1(const QuantLib::Time t) const {
    return kappa1_->params()[0]);
}

template <class TS> QuantLib::Real QGConstantParametrization<TS>::eta() const { return eta_->params()[0]; }

template <class TS> QuantLib::Real QGConstantParametrization<TS>::omega() const { return omega_->params()[0]; }

template <class TS> QuantLib::Array QGConstantParametrization<TS>::h(const QuantLib::Time t) const {
    Array res(this->n_);
    for (Size i = 0; i < this->n_; ++i)
        res[i] = std::exp(-kappaComp(i) * t);
    return res;
}

template <class TS>
const QuantLib::ext::shared_ptr<Parameter> QGConstantParametrization<TS>::parameter(const Size i) const {
    switch (i) {
    case 0:
        return sigma_;
    case 1:
        return kappa_;
    case 2:
        return sigma1_;
    case 3:
        return kappa1_;
    case 4:
        return eta_;
    case 5:
        return omega_;
    default:
        QL_FAIL("QGConstantParametrization::parameter(" << i << "): parameter index must be in 0...5");
    }
}

// typedef

typedef QGConstantParametrization<YieldTermStructure> IrQGConstantParametrization;

} // namespace QuantExt

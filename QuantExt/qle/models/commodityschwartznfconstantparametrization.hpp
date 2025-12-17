/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

/*! \file commodityschwartznfconstantparametrization.hpp
    \brief Commodity Schwartz n-factor parametrization with constant mean reversion and vol
    \ingroup models
*/

#pragma once

#include <qle/models/commodityschwartznfparametrization.hpp>

namespace QuantExt {

//! Commodity Schwartz n-factor Parametrization with m driving Brownian motions with constant reversion & vol
/*! \ingroup models
 */
class CommoditySchwartzNfConstantParametrization : public CommoditySchwartzNfParametrization {
public:
    CommoditySchwartzNfConstantParametrization(const QuantLib::Currency& currency,
                                               const std::string& name,
                                               const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                               const Handle<Quote>& fxSpotToday,
                                               const QuantLib::Matrix& sigma, 
                                               const QuantLib::Array& kappa,
                                               bool driftFreeState = false);

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    QuantLib::Matrix sigma_x(const QuantLib::Time t) const override;
    QuantLib::Matrix g(const QuantLib::Time t) const override;
    QuantLib::Array kappa(const QuantLib::Time t) const override;
    QuantLib::Matrix y(const QuantLib::Time t) const override;
    QuantLib::Array M(const QuantLib::Time t, const QuantLib::Time T) const override;
    //! 2 parameters sigma, kappa
    QuantLib::Size numberOfParameters() const override { return 2; }

protected:
    CommoditySchwartzNfConstantParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                               const QuantLib::Currency& currency,
                                               const std::string& name,
                                               const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                               const Handle<Quote>& fxSpotToday,
                                               bool driftFreeState = false);
    QuantLib::Size sigmaIndex(const QuantLib::Size i, const QuantLib::Size j) const;
    virtual double sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const;
    virtual double kappaComp(const QuantLib::Size i) const;

private:
    static constexpr QuantLib::Real zeroKappaCutoff_ = 1.0E-6;
    QuantLib::ext::shared_ptr<PseudoParameter> sigma_, kappa_;
};

// implementation
inline CommoditySchwartzNfConstantParametrization::CommoditySchwartzNfConstantParametrization(const QuantLib::Currency& currency,
                                                                                       const std::string& name,
                                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                                       const Handle<Quote>& fxSpotToday,
                                                                                       const QuantLib::Matrix& sigma, 
                                                                                       const QuantLib::Array& kappa,
                                                                                       bool driftFreeState)                                                                                       
    :CommoditySchwartzNfParametrization(kappa.size(), sigma.rows(), currency, name, priceCurve, fxSpotToday, driftFreeState),
    sigma_(QuantLib::ext::make_shared<PseudoParameter>(this->n_ * this->m_)),
    kappa_(QuantLib::ext::make_shared<PseudoParameter>(this->n_)) {

    QL_REQUIRE(sigma.columns() == kappa.size(), "CommoditySchwartzNfConstantParametrization: sigma ("
                                                    << sigma.rows() << "x" << sigma.columns()
                                                    << ") not consistent with kappa (" << kappa.size() << ")");

    for (Size i = 0; i < sigma.rows(); ++i)
        for (Size j = 0; j < sigma.columns(); ++j)
            sigma_->setParam(sigmaIndex(i, j), sigma(i, j));

    for (Size i = 0; i < kappa.size(); ++i)
        kappa_->setParam(i, kappa[i]);
}

// implementation
inline CommoditySchwartzNfConstantParametrization::CommoditySchwartzNfConstantParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                                                                       const QuantLib::Currency& currency,
                                                                                       const std::string& name,
                                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                                       const Handle<Quote>& fxSpotToday,
                                                                                       bool driftFreeState)                                                                                       
    :CommoditySchwartzNfParametrization(n, m, currency, name, priceCurve, fxSpotToday, driftFreeState) {
    QL_REQUIRE(n == m, "CommoditySchwartzNfConstantParametrization: dimensions n and m must be equal");
}

inline QuantLib::Size CommoditySchwartzNfConstantParametrization::sigmaIndex(const QuantLib::Size i, const QuantLib::Size j) const {
    return i * this->n_ + j;
}

inline double CommoditySchwartzNfConstantParametrization::sigmaComp(const QuantLib::Size i, const QuantLib::Size j) const {
    return sigma_->params()[sigmaIndex(i, j)];
}

inline double CommoditySchwartzNfConstantParametrization::kappaComp(const QuantLib::Size i) const {
    return kappa_->params()[i];
}

inline QuantLib::Matrix CommoditySchwartzNfConstantParametrization::sigma_x(const QuantLib::Time t) const {
    Matrix res(this->m_, this->n_);
    for (Size i = 0; i < this->m_; ++i)
        for (Size j = 0; j < this->n_; ++j)
            res(i, j) = sigmaComp(i, j);
    return res;
}

inline QuantLib::Matrix CommoditySchwartzNfConstantParametrization::g(const QuantLib::Time t) const {
    Matrix res(this->m_, this->n_);
    for (Size i = 0; i < this->m_; ++i)
        for (Size j = 0; j < this->n_; ++j){
            res(i, j) = sigmaComp(i, j);
            if (i==j)
                res(i, j) *= std::exp(kappaComp(i) *  t);
        }
    return res;
}

inline QuantLib::Array CommoditySchwartzNfConstantParametrization::kappa(const QuantLib::Time t) const {
    Array res(this->n_);
    for (Size i = 0; i < this->n_; ++i)
        res[i] = kappaComp(i);
    return res;
}

inline QuantLib::Matrix CommoditySchwartzNfConstantParametrization::y(const QuantLib::Time t) const {
    QuantLib::Matrix y(this->n_, this->n_, 0.0);
    for (Size i = 0; i < this->n_; ++i) {
        for (Size j = 0; j <= i; ++j) {
            QuantLib::Real tmp;
            if (std::abs(kappaComp(i) + kappaComp(j)) < zeroKappaCutoff_) {
                tmp = t;
            } else {
                tmp = (1.0 - std::exp(-(kappaComp(i) + kappaComp(j)) * t)) / (kappaComp(i) + kappaComp(j));
            }
            for (Size k = 0; k < this->m_; ++k) {
                y(i, j) += sigmaComp(k, i) * sigmaComp(k, j) * tmp;
            }
        }
    }
    for (Size i = 0; i < this->n_; ++i) {
        for (Size j = 0; j < i; ++j) {
            y(j, i) = y(i, j);
        }
    }
    return y;
}

inline QuantLib::Array CommoditySchwartzNfConstantParametrization::M(const QuantLib::Time t, const QuantLib::Time T) const {
    QL_REQUIRE(t <= T, "CommoditySchwartzNfConstantParametrization::m(" << t << "," << T << ") invalid, expected t < T");
    QuantLib::Array g(this->n_, 1.0);
    for (Size i = 0; i < this->n_; ++i) 
        g[i] = std::exp(-kappaComp(i) * (T - t));
    return g;
}

inline const QuantLib::ext::shared_ptr<Parameter> CommoditySchwartzNfConstantParametrization::parameter(const Size i) const {
    if (i == 0)
        return sigma_;
    else
        return kappa_;
}
} // namespace QuantExt

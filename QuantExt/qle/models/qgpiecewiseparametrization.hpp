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

/*! \file qgpiecewiseparametrization.hpp
    \brief QG n factor parametrization with piecewise constant reversion, vol, eta, omega
    \ingroup models
*/

#pragma once

#include <qle/models/qgparametrization.hpp>

namespace QuantExt {

//! QF nF Parametrization with m driving Brownian motions and piecewise reversion, vol
/*! \ingroup models
 */
template <class TS> class QGPiecewiseParametrization : public QGParametrization<TS> {
public:
    QGPiecewiseParametrization(const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                               const QuantLib::Array& times, const std::vector<Matrix>& sigma,
                               const std::vector<QuantLib::Array>& kappa, const std::vector<QuantLib::Real>& sigma1,
                               const std::vector<QuantLib::Real>& kappa1, const std::vector<QuantLib::Real>& eta,
                               const std::vector<QuantLib::Real>& omega, const std::string& name = std::string());

    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    const Array& parameterTimes(const Size) const override;

    QuantLib::Matrix sigma(const QuantLib::Time t) const override;
    QuantLib::Array kappa(const QuantLib::Time t) const override;
    QuantLib::Real eta(const QuantLib::Time t) const override;
    QuantLib::Real omega(const QuantLib::Time t) const override;
    QuantLib::Array h(const QuantLib::Time t) const override;

protected:
    QGPiecewiseParametrization(const QuantLib::Size n, const QuantLib::Size m, const QuantLib::Currency& currency,
                               const QuantLib::Handle<TS>& termStructure, const QuantLib::Array& times,
                               const std::string& name = std::string());

    QuantLib::Size timeIndex(const QuantLib::Time t) const;
    QuantLib::Size sigmaIndex(const QuantLib::Size i, const QuantLib::Size j, const QuantLib::Size timeIndex) const;
    virtual QuantLib::Size kappaIndex(const QuantLib::Size i, const QuantLib::Size timeIndex) const;

    virtual double sigmaComp(const QuantLib::Size i, const QuantLib::Size j, const QuantLib::Size timeIndex) const;
    virtual double kappaComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const;

    QuantLib::Matrix sigma_ind(const QuantLib::Size timeIndex) const;
    QuantLib::Array kappa_ind(const QuantLib::Size timeIndex) const;

    QuantLib::Array times_;
    QuantLib::ext::shared_ptr<PseudoParameter> sigma_, kappa_, eta_, omega_;
};

// implementation

template <class TS> QuantLib::Size QGPiecewiseParametrization<TS>::timeIndex(const QuantLib::Time t) const {
    return std::distance(times_.begin(), std::upper_bound(times_.begin(), times_.end(), t));
}

template <class TS>
QuantLib::Size QGPiecewiseParametrization<TS>::sigmaIndex(const QuantLib::Size i, const QuantLib::Size j,
                                                          const QuantLib::Size timeIndex) const {
    return i * ((this->n_ + 1) * (times_.size() + 1)) + j * (times_.size() + 1) + timeIndex;
}

template <class TS>
QuantLib::Size QGPiecewiseParametrization<TS>::kappaIndex(const QuantLib::Size i,
                                                          const QuantLib::Size timeIndex) const {
    return (times_.size() + 1) * i + timeIndex;
}

template <class TS>
double QGPiecewiseParametrization<TS>::sigmaComp(const QuantLib::Size i, const QuantLib::Size j,
                                                 const QuantLib::Size timeIndex) const {
    return sigma_->params()[sigmaIndex(i, j, timeIndex)];
}

template <class TS>
double QGPiecewiseParametrization<TS>::kappaComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const {
    return kappa_->params()[kappaIndex(i, timeIndex)];
}

template <class TS>
QGPiecewiseParametrization<TS>::QGPiecewiseParametrization(
    const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure, const QuantLib::Array& times,
    const std::vector<Matrix>& sigma, const std::vector<QuantLib::Array>& kappa,
    const std::vector<QuantLib::Real>& sigma1, const std::vector<QuantLib::Real>& kappa1,
    const std::vector<QuantLib::Real>& eta, const std::vector<QuantLib::Real>& omega, const std::string& name)
    : QGParametrization<TS>(kappa.front().size(), sigma.front().rows(), currency, termStructure,
                            name.empty() ? currency.code() : name),
      times_(times),
      sigma_(QuantLib::ext::make_shared<PseudoParameter>((this->n_ + 1) * (this->m_ + 1) * (times.size() + 1))),
      kappa_(QuantLib::ext::make_shared<PseudoParameter>((this->n_ + 1) * (times.size() + 1))),
      eta_(QuantLib::ext::make_shared<PseudoParameter>(times.size() + 1)),
      omega_(QuantLib::ext::make_shared<PseudoParameter>(times.size() + 1)) {

    for (Size i = 1; i < times_.size(); ++i) {
        QL_REQUIRE(times_[i] > times_[i - 1], "QGPiecewiseParametrization: times array must be strictly increasing");
    }

    QL_REQUIRE(sigma.size() == times_.size() + 1, "QGPiecewiseParametrization: sigma vector ("
                                                      << sigma.size() << ") not consistent with times ("
                                                      << times_.size() << ")");

    QL_REQUIRE(kappa.size() == times_.size() + 1, "QGPiecewiseParametrization: kappa vector ("
                                                      << kappa.size() << ") not consistent with times ("
                                                      << times_.size() << ")");

    QL_REQUIRE(sigma1.size() == times_.size() + 1, "QGPiecewiseParametrization: sigma1 vector ("
                                                       << sigma1.size() << ") not consistent with times ("
                                                       << times_.size() << ")");

    QL_REQUIRE(kappa1.size() == times_.size() + 1, "QGPiecewiseParametrization: kappa1 vector ("
                                                       << kappa1.size() << ") not consistent with times ("
                                                       << times_.size() << ")");

    QL_REQUIRE(eta.size() == times_.size() + 1, "QGPiecewiseParametrization: eta vector ("
                                                    << eta.size() << ") not consistent with times (" << times_.size()
                                                    << ")");

    QL_REQUIRE(omega.size() == times_.size() + 1, "QGPiecewiseParametrization: omega vector ("
                                                      << omega.size() << ") not consistent with times ("
                                                      << times_.size() << ")");

    QL_REQUIRE(sigma.front().columns() == kappa.front().size(),
               "QGPiecewiseParametrization: sigma (" << sigma.front().rows() << "x" << sigma.front().columns()
                                                     << ") not consistent with kappa (" << kappa.front().size() << ")");

    for (Size i = 0; i < times_.size(); ++i) {

        QL_REQUIRE(sigma[0].rows() == sigma[i + 1].rows(), "QGPiecewiseParametrization: sigm rows at time index "
                                                               << (i + 1) << " (" << sigma[i + 1].rows()
                                                               << ") inconsistent to time index 0 (" << sigma[0].rows()
                                                               << ")");
        QL_REQUIRE(sigma[0].columns() == sigma[i + 1].columns(), "QGPiecewiseParametrization: sigm rows at time index "
                                                                     << (i + 1) << " (" << sigma[i + 1].rows()
                                                                     << ") inconsistent to time index 0 ("
                                                                     << sigma[0].rows() << ")");
    }

    for (Size i = 0; i < this->m_ + 1; ++i) {
        for (Size j = 0; j < this->n_ + 1; ++j) {
            for (Size k = 0; k < times_.size() + 1; ++k) {
                sigma_->setParam(sigmaIndex(i, j, k), i < this->m_ && j < this->n_ ? sigma[k](i, j) : 0.0);
            }
        }
    }

    for (Size i = 0; i < this->n_; ++i) {
        for (Size k = 0; k < times_.size() + 1; ++k) {
            kappa_->setParam(kappaIndex(i, k), kappa[k][i]);
        }
    }

    for (Size k = 0; k < times_.size() + 1; ++k) {
        sigma_->setParam(sigmaIndex(this->m_, this->n_, k), sigma1[k]);
        kappa_->setParam(kappaIndex(this->n_, k), kappa1[k]);
        eta_->setParam(k, eta[k]);
        omega_->setParam(k, omega[k]);
    }
}

template <class TS>
QGPiecewiseParametrization<TS>::QGPiecewiseParametrization(const QuantLib::Size n, const QuantLib::Size m,
                                                           const QuantLib::Currency& currency,
                                                           const QuantLib::Handle<TS>& termStructure,
                                                           const QuantLib::Array& times, const std::string& name)
    : QGParametrization<TS>(n, m, currency, termStructure, name.empty() ? currency.code() : name), times_(times) {
    for (Size i = 1; i < times_.size(); ++i) {
        QL_REQUIRE(times_[i] > times_[i - 1], "QGPiecewiseParametrization: times array must be strictly increasing");
    }
}

template <class TS> QuantLib::Matrix QGPiecewiseParametrization<TS>::sigma_ind(const QuantLib::Size k) const {
    Matrix res(this->m_ + 1, this->n_ + 1);
    for (Size i = 0; i < this->m_ + 1; ++i)
        for (Size j = 0; j < this->n_ + 1; ++j)
            res(i, j) = sigmaComp(i, j, k);
    return res;
}

template <class TS> QuantLib::Array QGPiecewiseParametrization<TS>::kappa_ind(const QuantLib::Size k) const {
    Array res(this->n_ + 1);
    for (Size i = 0; i < this->n_ + 1; ++i)
        res[i] = kappaComp(i, k);
    return res;
}

template <class TS> QuantLib::Matrix QGPiecewiseParametrization<TS>::sigma(const QuantLib::Time t) const {
    return sigma_ind(timeIndex(t));
}

template <class TS> QuantLib::Array QGPiecewiseParametrization<TS>::kappa(const QuantLib::Time t) const {
    return kappa_ind(timeIndex(t));
}

template <class TS> QuantLib::Real QGPiecewiseParametrization<TS>::eta(const QuantLib::Time t) const {
    return eta_->params()[timeIndex(t)];
}

template <class TS> QuantLib::Real QGPiecewiseParametrization<TS>::omega(const QuantLib::Time t) const {
    return omega_->params()[timeIndex(t)];
}

template <class TS> QuantLib::Array QGPiecewiseParametrization<TS>::h(const QuantLib::Time t) const {
    Array res(this->n_ + 1, 1.0);
    Size k0 = timeIndex(t);
    for (Size k = 0; k <= k0; ++k) {
        for (Size i = 0; i < this->n_ + 1; ++i) {
            res[i] *= std::exp(-kappaComp(i, k) * ((k == k0 ? t : times_[k + 1]) - (k == 0 ? 0.0 : times_[k])));
        }
    }
    return res;
}

template <class TS>
const QuantLib::ext::shared_ptr<Parameter> QGPiecewiseParametrization<TS>::parameter(const Size i) const {
    switch (i) {
    case 0:
        return sigma_;
    case 1:
        return kappa_;
    case 2:
        return eta_;
    case 3:
        return omega_;
    default:
        QL_FAIL("QGPiecewiseParametrization::parameter(" << i << "): parameter index must be in 0...3");
    }
}

template <class TS> const Array& QGPiecewiseParametrization<TS>::parameterTimes(const Size) const { return times_; }

// typedef

typedef QGPiecewiseParametrization<YieldTermStructure> IrQGPiecewiseParametrization;

} // namespace QuantExt

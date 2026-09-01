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

/*! \file qgpiecewisestatisticalparametrization.hpp
    \brief QG n factor parametrization with piecewise constant reversion and vol
    \ingroup models
*/

#pragma once

#include <qle/models/qgpiecewiseparametrization.hpp>

namespace QuantExt {

/*! QG nF Parametrization with m driving Brownian motions and piecewise reversion, vol

    This is analoguous to HwPiecewiseStatisticalParametrization.

    The additional QG parameters sigma1, kapp1, eta, omega are piecewise constant
*/

/*! \ingroup models
 */

template <class TS> class QGPiecewiseStatisticalParametrization : public QGPiecewiseParametrization<TS> {
public:
    QGPiecewiseStatisticalParametrization(const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure,
                                          const QuantLib::Array& times, const QuantLib::Array& sigma0,
                                          const QuantLib::Array& kappa, const QuantLib::Array& sigmaRatios,
                                          const std::vector<QuantLib::Array>& loadings, const QuantLib::Array& sigma1,
                                          const QuantLib::Array& kappa1, const QuantLib::Array& eta,
                                          const QuantLib::Array& omega, const std::string& name = std::string());

    /*! we have parameters sigma0, kappa and qg params sigma1, kappa1,  eta, omega */
    QuantLib::Size numberOfParameters() const override { return 6; }
    const QuantLib::ext::shared_ptr<Parameter> parameter(const Size) const override;
    const Array& parameterTimes(const Size) const override;

private:
    QuantLib::Size sigma0Index(const QuantLib::Size timeIndex) const;
    QuantLib::Size kappaTimeIndepIndex(const QuantLib::Size i) const;

    double sigmaComp(const QuantLib::Size i, const QuantLib::Size j, const QuantLib::Size timeIndex) const override;
    double kappaComp(const QuantLib::Size i, const QuantLib::Size timeIndex) const override;

    QuantLib::Array sigmaRatios_;
    std::vector<QuantLib::Array> loadings_;

    std::vector<Size> loadingIndex_;

    QuantLib::ext::shared_ptr<PseudoParameter> sigma1_, kappa1_;
};

// implementation

template <class TS>
QuantLib::Size QGPiecewiseStatisticalParametrization<TS>::sigma0Index(const QuantLib::Size timeIndex) const {
    return timeIndex;
}

template <class TS>
QuantLib::Size QGPiecewiseStatisticalParametrization<TS>::kappaTimeIndepIndex(const QuantLib::Size i) const {
    return i;
}

template <class TS>
double QGPiecewiseStatisticalParametrization<TS>::sigmaComp(const QuantLib::Size i, const QuantLib::Size j,
                                                            const QuantLib::Size timeIndex) const {
    if (i == this->m_ || j == this->n_) {
        return (i == this->m_ && j == this->n_) ? sigma1_->params()[timeIndex] : 0.0;
    } else if (j >= loadingIndex_[i] && j < loadingIndex_[i + 1]) {
        return loadings_[i][j - loadingIndex_[i]] * this->sigma_->params()[sigma0Index(timeIndex)] * sigmaRatios_[i];
    } else {
        return 0;
    }
}

template <class TS>
double QGPiecewiseStatisticalParametrization<TS>::kappaComp(const QuantLib::Size i,
                                                            const QuantLib::Size timeIndex) const {
    if (i == this->n_)
        return kappa1_->params()[timeIndex];
    else
        return this->kappa_->params()[this->kappaTimeIndepIndex(i)];
}

template <class TS>
QGPiecewiseStatisticalParametrization<TS>::QGPiecewiseStatisticalParametrization(
    const QuantLib::Currency& currency, const QuantLib::Handle<TS>& termStructure, const QuantLib::Array& times,
    const Array& sigma0, const QuantLib::Array& kappa, const QuantLib::Array& sigmaRatios,
    const std::vector<QuantLib::Array>& loadings, const QuantLib::Array& sigma1, const QuantLib::Array& kappa1,
    const QuantLib::Array& eta, const QuantLib::Array& omega, const std::string& name)
    : QGPiecewiseParametrization<TS>(kappa.size(), sigmaRatios.size(), currency, termStructure, times,
                                     name.empty() ? currency.code() : name),
      sigmaRatios_(sigmaRatios), loadings_(loadings) {

    this->sigma_ = QuantLib::ext::make_shared<PseudoParameter>(this->times_.size() + 1);
    this->kappa_ = QuantLib::ext::make_shared<PseudoParameter>(this->n_);
    this->sigma1_ = QuantLib::ext::make_shared<PseudoParameter>(this->times_.size() + 1);
    this->kappa1_ = QuantLib::ext::make_shared<PseudoParameter>(this->times_.size() + 1);
    this->eta_ = QuantLib::ext::make_shared<PseudoParameter>(this->times_.size() + 1);
    this->omega_ = QuantLib::ext::make_shared<PseudoParameter>(this->times_.size() + 1);

    QL_REQUIRE(sigma1.size() == this->times_.size() + 1, "QGPiecewiseStatisticalParametrization: sigma1 vector ("
                                                             << sigma1.size() << ") not consistent with times ("
                                                             << this->times_.size() << ")");

    QL_REQUIRE(kappa1.size() == this->times_.size() + 1, "QGPiecewiseStatisticalParametrization: kappa1 vector ("
                                                             << kappa1.size() << ") not consistent with times ("
                                                             << this->times_.size() << ")");

    QL_REQUIRE(eta.size() == this->times_.size() + 1, "QGPiecewiseStatisticalParametrization: eta vector ("
                                                          << eta.size() << ") not consistent with times ("
                                                          << this->times_.size() << ")");

    QL_REQUIRE(omega.size() == this->times_.size() + 1, "QGPiecewiseStatisticalParametrization: omega vector ("
                                                            << omega.size() << ") not consistent with times ("
                                                            << this->times_.size() << ")");

    for (Size i = 1; i < this->times_.size(); ++i) {
        QL_REQUIRE(this->times_[i] > this->times_[i - 1],
                   "QGPiecewiseParametrization: times array must be strictly increasing");
    }

    Size totalNumberLoadings = std::accumulate(loadings_.begin(), loadings_.end(), 0,
                                               [](double res, const Array& x) { return x.size() + res; });

    QL_REQUIRE(totalNumberLoadings == kappa.size(), "QGPiecewiseStatisticalParametrization: total number of loadings ("
                                                        << totalNumberLoadings << ") inconsistent to kappa ("
                                                        << kappa.size() << ")");

    QL_REQUIRE(loadings_.size() == sigmaRatios_.size(), "QGPiecewiseStatisticalParametrization: loading rows ("
                                                            << loadings_.size() << ") inconsistent to sigmaRatios ("
                                                            << sigmaRatios_.size() << ")");

    Size tmp = 0;
    for (auto const& l : loadings_) {
        loadingIndex_.push_back(tmp);
        tmp += l.size();
    }
    loadingIndex_.push_back(tmp);

    for (Size k = 0; k < this->times_.size() + 1; ++k) {
        this->sigma_->setParam(sigma0Index(k), sigma0[k]);
    }

    for (Size i = 0; i < this->n_; ++i)
        this->kappa_->setParam(kappaTimeIndepIndex(i), kappa[i]);

    for (Size k = 0; k < this->times_.size() + 1; ++k) {
        this->sigma1_->setParam(k, sigma1[k]);
        this->kappa1_->setParam(k, kappa1[k]);
        this->eta_->setParam(k, eta[k]);
        this->omega_->setParam(k, omega[k]);
    }
}

template <class TS>
const QuantLib::ext::shared_ptr<Parameter> QGPiecewiseStatisticalParametrization<TS>::parameter(const Size i) const {
    switch (i) {
    case 0:
        return this->sigma_;
    case 1:
        return this->kappa_;
    case 2:
        return sigma1_;
    case 3:
        return kappa1_;
    case 4:
        return this->eta_;
    case 5:
        return this->omega_;
    default:
        QL_FAIL("QGPiecewiseStatisticalParametrization::parameter(" << i << "): parameter index must be in 0...5");
    }
}

template <class TS> const Array& QGPiecewiseStatisticalParametrization<TS>::parameterTimes(const Size i) const {
    static Array empty;
    if (i == 1)
        return empty;
    else
        return this->times_;
}

// typedef

typedef QGPiecewiseStatisticalParametrization<YieldTermStructure> IrQGPiecewiseStatisticalParametrization;

} // namespace QuantExt

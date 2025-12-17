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

/*! \file commodityschwartznfparametrization.hpp
    \brief Commodity Schwartz n factor parametrization
    \ingroup models
*/

#pragma once

#include <qle/models/parametrization.hpp>
#include <ql/handle.hpp>
#include <qle/termstructures/pricetermstructure.hpp>
#include <ql/math/array.hpp>
#include <ql/math/matrix.hpp>

namespace QuantExt {

//! Commodity Schwartz n-factor Parametrization with m driving Brownian motions
/*! \ingroup models
 */
class CommoditySchwartzNfParametrization : public Parametrization {
    
public:
    CommoditySchwartzNfParametrization(const QuantLib::Size n, const QuantLib::Size m, 
                                        const QuantLib::Currency& currency,
                                        const std::string& name,
                                        const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                        const Handle<Quote>& fxSpotToday,
                                        bool driftFreeState = false);

    /*! sigma_x is a n x n matrix, see  Commodity model paper (2.22) this */
    virtual QuantLib::Matrix sigma_x(const QuantLib::Time t) const = 0;

    /*! g is a n x n matrix */
    virtual QuantLib::Matrix g(const QuantLib::Time t) const = 0;


    /* kappa(t) is an n-array representing the diag matrix, see (2.17) */
    virtual QuantLib::Array kappa(const QuantLib::Time t) const = 0;

    /*! y(t) is an n x n matrix, see (2.7) */
    virtual QuantLib::Matrix y(const QuantLib::Time t) const;

    /*! m(t,T) is an n-array, see (2.10) and (2.16) with seasonality adjustment */
    virtual QuantLib::Array M(const QuantLib::Time t, const QuantLib::Time T) const;

    /*! the underlying term structure */
    Handle<QuantExt::PriceTermStructure> priceCurve() const { return priceCurve_; }

    virtual QuantLib::Size n() const { return n_; }
    virtual QuantLib::Size m() const { return m_; }

    void update() const override;
    bool driftFreeState() const { return driftFreeState_; }
protected:
    QuantLib::Size n_;
    QuantLib::Size m_;

private:
    const QuantLib::Handle<QuantExt::PriceTermStructure> priceCurve_;
    const Handle<Quote> fxSpotToday_;
    std::string comName_;
    bool driftFreeState_;
};

// implementation
inline CommoditySchwartzNfParametrization::CommoditySchwartzNfParametrization(const QuantLib::Size n, const QuantLib::Size m, 
                                                                       const QuantLib::Currency& currency,
                                                                       const std::string& name,
                                                                       const Handle<QuantExt::PriceTermStructure>& priceCurve,
                                                                       const Handle<Quote>& fxSpotToday,
                                                                       bool driftFreeState)
    : Parametrization(currency, name), n_(n), m_(m), priceCurve_(priceCurve), fxSpotToday_(fxSpotToday), comName_(name), driftFreeState_(driftFreeState) {
    QL_REQUIRE(n_ == m_, "CommoditySchwartzNfParametrization: n must be equal to m");
}

inline QuantLib::Matrix CommoditySchwartzNfParametrization::y(const Time t) const {
    QL_FAIL("CommoditySchwartzNfParametrization::y(t) not implemented");
}

inline QuantLib::Array CommoditySchwartzNfParametrization::M(const QuantLib::Time t, const QuantLib::Time T) const {
    QL_FAIL("HwParametrization::m(t, T) not implemented");
}

inline void CommoditySchwartzNfParametrization::update() const { Parametrization::update(); }

} // namespace QuantExt

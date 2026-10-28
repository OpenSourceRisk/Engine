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

/*! \file commodityschwartznfstateprocess.hpp
    \brief COM state process for the multi-factor Schwartz model
    \ingroup processes
*/

#ifndef quantext_com_schwartz_nf_stateprocess_hpp
#define quantext_com_schwartz_nf_stateprocess_hpp

#include <ql/stochasticprocess.hpp>
#include <ql/processes/pathindependentcache.hpp>
#include <qle/models/commodityschwartznfmodel.hpp>
#include <ql/processes/eulerdiscretization.hpp>

namespace QuantExt {
using namespace QuantLib;

//! COM Schwartz model multi-factor state process
/*! \ingroup processes
 */
class CommoditySchwartzNfStateProcess : public StochasticProcess {
public:
    CommoditySchwartzNfStateProcess(const QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization>& parametrization,
                                    const CommoditySchwartzNfModel::Discretization discretization = CommoditySchwartzNfModel::Discretization::Euler)
    : StochasticProcess(discretization == CommoditySchwartzNfModel::Discretization::Euler ? QuantLib::ext::make_shared<EulerDiscretization>() : nullptr),
    parametrization_(parametrization), discretization_(discretization) {
        QL_REQUIRE(discretization_ == CommoditySchwartzNfModel::Discretization::Euler,
                   "CommoditySchwartzNfStateProcess only supports dicsretization Euler");
    }
    // StochasticProcess interface
    //@{
    Size size() const override {
        return parametrization_->n();
    }
    Size factors() const override {
        return parametrization_->m();
    }

    Array initialValues() const override;
    Array drift(Time t, const Array& s) const override;
    Matrix diffusion(Time t, const Array& s) const override;
    //@}

    // Enables and resets caching for a fixed, repeated time grid; zero disables caching.
    void resetCache(const Size timeSteps) const override;
private:
    QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization> parametrization_;
    CommoditySchwartzNfModel::Discretization discretization_;
    mutable PathIndependentCache<Array> kappaCache_;
    mutable PathIndependentCache<Matrix> diffusionCache_;
};

} // namespace QuantExt

#endif

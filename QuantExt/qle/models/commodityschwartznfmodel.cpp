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

#include <qle/models/commodityschwartzmodel.hpp>
#include <qle/processes/commodityschwartznfstateprocess.hpp>

namespace QuantExt {

CommoditySchwartzNfModel::CommoditySchwartzNfModel(const QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization>& parametrization, 
                                                   const Discretization discretization)
    : parametrization_(parametrization), discretization_(discretization) {
    
    QL_REQUIRE(parametrization_ != nullptr, "CommoditySchwartzModel: parametrization is null");
    if (QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzNfPiecewiseParametrization>(parametrization)){
        arguments_.resize(2);
        arguments_[0] = parametrization_->parameter(0);
        arguments_[1] = parametrization_->parameter(1);
    } else if (QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzNfConstantParametrization>(parametrization)
           && !QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization)){
        arguments_.resize(2);
        arguments_[0] = parametrization_->parameter(0);
        arguments_[1] = parametrization_->parameter(1);
    }else if (QuantLib::ext::dynamic_pointer_cast<CommoditySchwartzNfConstantParametrizationWithSeasonality>(parametrization)
          && !QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization)){
        arguments_.resize(3);
        arguments_[0] = parametrization_->parameter(0);
        arguments_[1] = parametrization_->parameter(1);
        arguments_[2] = parametrization_->parameter(2);
    } else if (QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization)){
        arguments_.resize(parametrization_->numberOfParameters());
        arguments_[0] = parametrization_->parameter(0);
        arguments_[1] = parametrization_->parameter(1);
        arguments_[2] = parametrization_->parameter(2);
        arguments_[3] = parametrization_->parameter(3);
        arguments_[4] = parametrization_->parameter(4);
        if (parametrization_->numberOfParameters() == 6)
            arguments_[5] = parametrization_->parameter(5);
    } else
        QL_FAIL("Parametrization for CommoditySchwartzNfModel is not supported");

    stateProcess_ = QuantLib::ext::make_shared<CommoditySchwartzNfStateProcess>(parametrization_, discretization_);
}

QuantLib::Real CommoditySchwartzNfModel::forwardPrice(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                                    const QuantLib::Handle<QuantExt::PriceTermStructure>& priceCurve) const {
    QL_REQUIRE(T >= t && t >= 0.0, "T(" << T << ") >= t(" << t << ") >= 0 required in CommoditySchwartzModel::forwardPrice");
    Real f0T = priceCurve.empty() ? parametrization_->priceCurve()->price(T) : priceCurve->price(T);

    QuantLib::Matrix yt = parametrization_->y(t);
    QuantLib::Array mtT = parametrization_->M(t, T);
    bool driftFreeState = parametrization_->driftFreeState();
    if (!driftFreeState)
        // with drift, see (2.22)
        return f0T * std::exp(QuantLib::DotProduct(mtT, -0.5 * yt * mtT)+ QuantLib::DotProduct(mtT, x));
    else {
        // no drift adjustment, see (2.14)
        QuantLib::Array m0T = parametrization_->M(0, T);
        return f0T * std::exp(QuantLib::DotProduct(mtT, -0.5 * yt * mtT)+ QuantLib::DotProduct(m0T, x));
    }
}

void CommoditySchwartzNfModel::generateArguments() { parametrization_->updateParametrization(); }

void CommoditySchwartzNfModel::calibrateAndersenSeasonalityIterative(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, 
                                                            OptimizationMethod& method,
                                                            const EndCriteria& endCriteria, 
                                                            const Constraint& constraint, 
                                                            const std::vector<Real>& weights) {
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> params = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization_);
    QL_REQUIRE(params, "calibrateAndersenSeasonalityIterative supports only CommoditySchwartz2fAndersenParametrization");
    for (Size i = 0; i < helpers.size(); ++i) {
        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
        calibrate(h, method, endCriteria, constraint, weights, MoveSeasonalityParameter(i));
    }
    update();
}

std::vector<bool> CommoditySchwartzNfModel::MoveSeasonalityParameter(const Size i) {
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> params = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization_);
    QL_REQUIRE(params, "MoveSeasonalityParameter only works for CommoditySchwartz2fAndersenParametrization");
    QL_REQUIRE(i < parametrization_->parameter(4)->size(),
                "seasonality index (" << i << ") out of range 0..." << parametrization_->parameter(4)->size() - 1);
    Size numberOfParams = parametrization_->parameter(0)->size() + parametrization_->parameter(1)->size() + parametrization_->parameter(2)->size() + parametrization_->parameter(3)->size();
    Size numberOfSeasonalityParams = parametrization_->parameter(4)->size() + (parametrization_->numberOfParameters() == 6 ? parametrization_->parameter(5)->size() : 0);
    std::vector<bool> res(numberOfParams + numberOfSeasonalityParams, true);
    res[numberOfParams + i] = false;
    return res;
}
    
void CommoditySchwartzNfModel::calibrateAndersenPeriodicSeasonalityIterative(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, 
                                                            OptimizationMethod& method,
                                                            const EndCriteria& endCriteria, 
                                                            const Constraint& constraint, 
                                                            const std::vector<Real>& weights) {
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> params = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization_);
    QL_REQUIRE(params, "calibrateAndersenPeriodicSeasonalityIterative supports only CommoditySchwartz2fAndersenParametrization");
    for (Size i = 0; i < helpers.size(); ++i) {
        std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> h(1, helpers[i]);
        calibrate(h, method, endCriteria, constraint, weights, MovePeriodicSeasonalityParameter(i));
    }
    update();
}

std::vector<bool> CommoditySchwartzNfModel::MovePeriodicSeasonalityParameter(const Size i) {
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> params = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization_);
    QL_REQUIRE(params, "MovePeriodicSeasonalityParameter only works for CommoditySchwartz2fAndersenParametrization");
    QL_REQUIRE(parametrization_->numberOfParameters() == 6, "MovePeriodicSeasonalityParameter only works for parametrizations with periodic seasonality (6 parameters)");
    QL_REQUIRE(i < parametrization_->parameter(5)->size(),
                "periodic seasonality index (" << i << ") out of range 0..." << parametrization_->parameter(5)->size() - 1);
    Size numberOfParams = parametrization_->parameter(0)->size() + parametrization_->parameter(1)->size() + parametrization_->parameter(2)->size() + parametrization_->parameter(3)->size() + parametrization_->parameter(4)->size();
    Size numberOfPeriodicSeasonalityParams = parametrization_->parameter(5)->size();
    std::vector<bool> res(numberOfParams + numberOfPeriodicSeasonalityParams, true);
    res[numberOfParams + i] = false;
    return res;
}

void CommoditySchwartzNfModel::calibrateAndersenGlobal(const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, 
                            OptimizationMethod& method,
                            const EndCriteria& endCriteria,
                            const std::map<Size, bool>& toCalibrate, 
                            const Constraint& constraint,
                            const std::vector<Real>& weights){                             
    QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenParametrization> params = QuantLib::ext::dynamic_pointer_cast<CommoditySchwartz2fAndersenParametrization>(parametrization_);
    QL_REQUIRE(params, "calibrateAndersenGlobal only works for CommoditySchwartz2fAndersenParametrization"); 
    
    Size numberOfParams = parametrization_->parameter(0)->size() + parametrization_->parameter(1)->size() + parametrization_->parameter(2)->size() + parametrization_->parameter(3)->size() + parametrization_->parameter(4)->size();
    if (parametrization_->numberOfParameters() == 6)
        numberOfParams += parametrization_->parameter(5)->size();
    std::vector<bool> fixedParams(numberOfParams, true);
    // Update fixedParams with parameters that need to be calibrated.
    for (const auto& kv : toCalibrate) {
        if (kv.second) {
            // offset is the cumulative size of all preceding parameter blocks, which are not uniformly sized
            Size offset = 0;
            for (Size p = 0; p < kv.first; ++p)
                offset += parametrization_->parameter(p)->size();
            for (Size i = 0; i < parametrization_->parameter(kv.first)->size(); i++){
                fixedParams[offset + i] = false;
            }
        }
    }
    // Perform the calibration
    calibrate(helpers, method, endCriteria, constraint, weights, fixedParams);
    update();
}

} // namespace QuantExt

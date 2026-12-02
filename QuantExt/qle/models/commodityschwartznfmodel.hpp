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

/*! \file commodityschwartznfmodel.hpp
    \brief Commodity Schwartz multi-factor model
    \ingroup models
*/

#pragma once

#include <qle/models/commodityschwartz2fandersenparametrization.hpp>
#include <qle/models/commodityschwartznfconstantparametrization.hpp>
#include <qle/models/commodityschwartznfpiecewiseparametrization.hpp>
#include <qle/models/commodityschwartznfparametrization.hpp>
#include <qle/models/commoditymodel.hpp>
#include <qle/models/commodelcalibrationinfo.hpp>

#include <ql/math/comparison.hpp>

namespace QuantExt {

/*! Andersen (2008): Markov Models for Commodity Futures: Theory and Practice.
    Parameters: sigma_x(t) and kappa(t)
*/
class CommoditySchwartzNfModel : public CommodityModel {
public:
    enum class Discretization { Euler, Exact };

    CommoditySchwartzNfModel(const QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization>& parametrization, 
            const Discretization discretization = Discretization::Euler);

    // CommodityModel interface
    const QuantLib::ext::shared_ptr<Parametrization> parametrizationBase() const override { return parametrization_; }
    Handle<PriceTermStructure> termStructure() const override { return parametrization_->priceCurve(); }
    const Currency& currency() const override { return parametrization_->currency(); }
    Size n() const override { return parametrization_->n(); }
    Size m() const override { return parametrization_->m(); }
    Size n_aux() const override { return 0;}
    Size m_aux() const override { return 0;}

    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess() const override { return stateProcess_; }
    QuantLib::Real forwardPrice(const QuantLib::Time t, const QuantLib::Time T, const QuantLib::Array& x,
                                const QuantLib::Handle<QuantExt::PriceTermStructure>& priceCurve
                                = QuantLib::Handle<QuantExt::PriceTermStructure>()) const override;

    //! Schwartz model specific methods
    const QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization> parametrization() const { return parametrization_; }

    //! observer and linked calibrated model interface
    void generateArguments() override;

    /*! calibrate com sesonalitites to a sequence of options with expiry times equal to step times in the parametrization */
    void calibrateAndersenSeasonalityIterative(
        const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
        const EndCriteria& endCriteria, const Constraint& constraint = {}, const std::vector<Real>& weights = {});

    /*! calibrate com sesonalitites to a sequence of options with expiry times equal to step times in the parametrization */
    void calibrateAndersenPeriodicSeasonalityIterative(
        const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
        const EndCriteria& endCriteria, const Constraint& constraint = {}, const std::vector<Real>& weights = {});

    /*! calibration constraints, these can be used directly, or
        through the customized calibrate methods above */
    std::vector<bool> MoveSeasonalityParameter(const Size i);

    /*! calibration constraints, these can be used directly, or
        through the customized calibrate methods above */
    std::vector<bool> MovePeriodicSeasonalityParameter(const Size i);

    /*! calibrate parameters globally to a set of com options */
    void calibrateAndersenGlobal(
        const std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>>& helpers, OptimizationMethod& method,
        const EndCriteria& endCriteria, const std::map<Size, bool>& toCalibrate, const Constraint& constraint = {}, const std::vector<Real>& weights = {});
    
    /*! set info on how the model was calibrated */
    void setCalibrationInfo(const CommoditySchwartzNfAndersenCalibrationInfo& calibrationInfo) { calibrationInfo_ = calibrationInfo; }
    
    /*! get info on how the model was calibrated */
    const CommoditySchwartzNfAndersenCalibrationInfo& getCalibrationInfo() const { return calibrationInfo_; }
private:
    QuantLib::ext::shared_ptr<CommoditySchwartzNfParametrization> parametrization_;
    Discretization discretization_;
    QuantLib::ext::shared_ptr<StochasticProcess> stateProcess_;
    CommoditySchwartzNfAndersenCalibrationInfo calibrationInfo_;
};

} // namespace QuantExt

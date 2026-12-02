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

/*! \file ored/model/qgbuilder.hpp
    \brief Build a qg model
    \ingroup models
*/

#pragma once

#include <ored/model/irqgmodeldata.hpp>
#include <ored/model/irmodelbuilder.hpp>

#include <qle/models/qgmodel.hpp>

namespace ore {
namespace data {

using namespace QuantLib;
using namespace QuantExt;

//! Builder for a QG model component
class QGBuilder : public IrModelBuilder {
public:
    QGBuilder(
        const QuantLib::ext::shared_ptr<ore::data::Market>& market, const QuantLib::ext::shared_ptr<QGModelData>& data,
        const IrModel::Measure measure = IrModel::Measure::BA,
        const QGModel::Discretization discretization = QGModel::Discretization::Euler,
        const bool evaluateBankAccount = true, const std::string& configuration = Market::defaultConfiguration,
        Real bootstrapTolerance = 0.001, const bool continueOnError = false,
        const std::string& referenceCalibrationGrid = "", const bool setCalibrationInfo = false,
        const std::string& id = "unknown",
        BlackCalibrationHelper::CalibrationErrorType calibrationErrorType = BlackCalibrationHelper::RelativePriceError,
        const bool allowChangingFallbacksUnderScenarios = false, const bool allowModelFallbacks = false,
        const bool dontCalibrate = false, const Real maxAtmStdDev = 3.0);

    QuantLib::Handle<QuantExt::QGModel> modelAsQG() const;

private:
    void initParametrization() const override;
    void calibrate() const override;
    QuantLib::ext::shared_ptr<PricingEngine> getPricingEngine() const override;

    bool setCalibrationInfo_ = false;
    IrModel::Measure measure_ = IrModel::Measure::BA;
    QGModel::Discretization discretization_;
    bool evaluateBankAccount_;

    mutable Date parametrizationInitializedOnAnchorDate_;
    mutable QuantLib::RelinkableHandle<QuantExt::QGModel> modelQG_;
    mutable Size swaptionEngineMcSamples_;
};

} // namespace data
} // namespace ore

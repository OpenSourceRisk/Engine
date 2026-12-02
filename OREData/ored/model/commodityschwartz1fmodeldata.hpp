/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

/*! \file model/commodityschwartzmodeldata.hpp
    \brief COM component data for the cross asset model
    \ingroup models
*/

#pragma once

#include <vector>

#include <ql/time/daycounters/actualactual.hpp>
#include <ql/types.hpp>
#include <ql/math/optimization/levenbergmarquardt.hpp>

#include <qle/models/crossassetmodel.hpp>

#include <ored/configuration/conventions.hpp>
#include <ored/marketdata/market.hpp>
#include <ored/model/lgmdata.hpp>
#include <ored/utilities/xmlutils.hpp>
#include <ored/model/commodityschwartzmodeldata.hpp>

namespace ore {
namespace data {
using namespace QuantLib;

//! 1F COM Schwartz Model Parameters
/*!
  Specification for a COM model component with lognormal forwards in the Cross Asset LGM. 
  This class covers the CommoditySchwartz parametrization.
  \ingroup models
*/
class CommoditySchwartz1fData : public CommoditySchwartzData {
public:
    //! Default constructor
    CommoditySchwartz1fData(bool driftFreeState = false,
                          QuantLib::ext::shared_ptr<OptimizationMethod> optimizationMethod = QuantLib::ext::make_shared<LevenbergMarquardt>(1E-8, 1E-8, 1E-8),
                          EndCriteria endCriteria = EndCriteria(1000, 500, 1E-8, 1E-8, 1E-8),
                          Constraint constraint = Constraint(),
                          BlackCalibrationHelper::CalibrationErrorType calibrationErrorType = BlackCalibrationHelper::RelativePriceError)
        : CommoditySchwartzData(driftFreeState, optimizationMethod, endCriteria, constraint, calibrationErrorType) {}

    //! Detailed constructor
    CommoditySchwartz1fData(std::string name, std::string currency, CalibrationType calibrationType,
                          bool calibrateSigma, Real sigma,
                          bool calibrateKappa, Real kappa,
                          bool calibrateSeasonality = false,
                          ParamType seasonalityType = ParamType::Constant,
                          std::vector<Time> seasonalityTimes = std::vector<Time>(),
                          std::vector<Real> seasonalityValues = {0.0},
                          std::vector<std::string> optionExpiries = std::vector<std::string>(),
                          std::vector<std::string> optionStrikes = std::vector<std::string>(),
                          QuantLib::ext::shared_ptr<OptimizationMethod> optimizationMethod = QuantLib::ext::make_shared<LevenbergMarquardt>(1E-8, 1E-8, 1E-8),
                          EndCriteria endCriteria = EndCriteria(1000, 500, 1E-8, 1E-8, 1E-8),
                          Constraint constraint = Constraint(),
                          BlackCalibrationHelper::CalibrationErrorType calibrationErrorType = BlackCalibrationHelper::RelativePriceError,
                          bool driftFreeState = false,
                          bool periodicExtrapolation = false,
                          Size periodPillars = 0,
                          Real periodLength = 1.0,
                          std::vector<Real> periodicInitialValues = std::vector<Real>())
        : CommoditySchwartzData(name, currency, calibrationType, optionExpiries, optionStrikes, optimizationMethod, endCriteria, constraint, calibrationErrorType, driftFreeState),
          calibrateSigma_(calibrateSigma), sigmaType_(ParamType::Constant), sigmaValue_(sigma),
          calibrateKappa_(calibrateKappa),kappaType_(ParamType::Constant), kappaValue_(kappa),
          calibrateSeasonality_(calibrateSeasonality), seasonalityType_(seasonalityType), 
          seasonalityTimes_(seasonalityTimes), seasonalityValues_(seasonalityValues),
          periodicExtrapolation_(periodicExtrapolation), periodPillars_(periodPillars),
          periodLength_(periodLength), periodicInitialValues_(periodicInitialValues) {}

    //! \name Setters/Getters
    //@{
    bool& calibrateSigma() { return calibrateSigma_; }
    ParamType& sigmaParamType() { return sigmaType_; }
    Real& sigmaValue() { return sigmaValue_; }
    bool& calibrateKappa() { return calibrateKappa_; }
    ParamType& kappaParamType() { return kappaType_; }
    Real& kappaValue() { return kappaValue_; }
    bool& calibrateSeasonality() { return calibrateSeasonality_; }
    ParamType& seasonalityParamType() { return seasonalityType_; }
    std::vector<Time>& seasonalityTimes() { return seasonalityTimes_; }
    std::vector<Real>& seasonalityValues() { return seasonalityValues_; }
    bool& periodicExtrapolation() { return periodicExtrapolation_; }
    Size& periodPillars() { return periodPillars_; }
    Real& periodLength() { return periodLength_; }
    std::vector<Real>& periodicInitialValues() { return periodicInitialValues_; }
    //@}

     //! \name Serialisation
    //@{
    virtual void fromXML(XMLNode* node) override;
    virtual XMLNode* toXML(XMLDocument& doc) const override;
    //@}

    //! \name Operators
    //@{
    bool operator==(const CommoditySchwartz1fData& rhs);
    bool operator!=(const CommoditySchwartz1fData& rhs);
    //@}

private:
    bool calibrateSigma_ = false;
    ParamType sigmaType_ = ParamType::Constant;
    Real sigmaValue_ = 0.0;
    bool calibrateKappa_ = false;
    ParamType kappaType_ = ParamType::Constant;
    Real kappaValue_ = 0.0;
    bool calibrateSeasonality_ = false;
    ParamType seasonalityType_ = ParamType::Constant;
    std::vector<Time> seasonalityTimes_;
    std::vector<Real> seasonalityValues_ = {0.0};
    bool periodicExtrapolation_ = false;
    Size periodPillars_ = 0;
    Real periodLength_ = 1.0;
    std::vector<Real> periodicInitialValues_;
};
} // namespace data
} // namespace ore

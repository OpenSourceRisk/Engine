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

/*! \file model/commodityschwartz2fandersenmodeldata.hpp
    \brief COM (with 2F-Andersen parametrisation) component data for the cross asset model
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
#include <ored/model/commodityschwartzmodeldata.hpp>
#include <ored/model/lgmdata.hpp>
#include <ored/utilities/xmlutils.hpp>

namespace ore {
namespace data {
using namespace QuantLib;

//! Two-factor COM Schwartz Model with Andersen Parameters
/*!
  Specification for a COM model component with lognormal forwards in the Cross Asset (BA). 
  This class covers the CommoditySchwartz two-factor Andersen parametrization.
  \ingroup models
*/
class CommoditySchwartz2fAndersenData : public CommoditySchwartzData {
public:
    //! Default constructor
    CommoditySchwartz2fAndersenData(bool driftFreeState = false,
                          QuantLib::ext::shared_ptr<OptimizationMethod> optimizationMethod = QuantLib::ext::make_shared<LevenbergMarquardt>(1E-8, 1E-8, 1E-8),
                          EndCriteria endCriteria = EndCriteria(1000, 500, 1E-8, 1E-8, 1E-8),
                          Constraint constraint = Constraint(),
                          BlackCalibrationHelper::CalibrationErrorType calibrationErrorType = BlackCalibrationHelper::RelativePriceError);

    //! Detailed constructor
    CommoditySchwartz2fAndersenData(std::string name, std::string currency, CalibrationType calibrationType,
                          bool calibrateSigmaShort, Real sigmaShort,
                          bool calibrateSigmaLong, Real sigmaLong,
                          bool calibrateRho, Real rho,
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
                          std::vector<Real> periodicInitialValues = std::vector<Real>());

    //! \name Setters/Getters
    //@{
    bool& calibrateSigmaShort() { return calibrateSigmaShort_; }
    Real& sigmaShortValue() { return sigmaShortValue_; }
    bool& calibrateSigmaLong() { return calibrateSigmaLong_; }
    Real& sigmaLongValue() { return sigmaLongValue_; }
    bool& calibrateRho() { return calibrateRho_; }
    Real& rhoValue() { return rhoValue_; }
    bool& calibrateKappa() { return calibrateKappa_; }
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
    bool operator==(CommoditySchwartz2fAndersenData& rhs);
    bool operator!=(CommoditySchwartz2fAndersenData& rhs);
    //@}

    //! Reset member variables to defaults
    virtual void reset() override;

private:
    bool calibrateSigmaShort_ = false;
    Real sigmaShortValue_ = 0.0;
    bool calibrateSigmaLong_ = false;
    Real sigmaLongValue_ = 0.0;
    bool calibrateRho_ = false;
    Real rhoValue_ = 0.0;
    bool calibrateKappa_ = false;
    Real kappaValue_ = 0.0;
    bool calibrateSeasonality_ = false;
    ParamType seasonalityType_ = ParamType::Piecewise;
    std::vector<Time> seasonalityTimes_;
    std::vector<Real> seasonalityValues_ = {0.0};
    bool periodicExtrapolation_ = false;
    Size periodPillars_ = 0;
    Real periodLength_ = 1.0;
    std::vector<Real> periodicInitialValues_;
};

inline CommoditySchwartz2fAndersenData::CommoditySchwartz2fAndersenData(bool driftFreeState,
                          QuantLib::ext::shared_ptr<OptimizationMethod> optimizationMethod,
                          EndCriteria endCriteria,
                          Constraint constraint,
                          BlackCalibrationHelper::CalibrationErrorType calibrationErrorType)
        : CommoditySchwartzData(driftFreeState, optimizationMethod, endCriteria, constraint, calibrationErrorType) {}

inline CommoditySchwartz2fAndersenData::CommoditySchwartz2fAndersenData(std::string name, std::string currency, CalibrationType calibrationType,
                          bool calibrateSigmaShort, Real sigmaShort,
                          bool calibrateSigmaLong, Real sigmaLong,
                          bool calibrateRho, Real rho,
                          bool calibrateKappa, Real kappa,
                          bool calibrateSeasonality,
                          ParamType seasonalityType,
                          std::vector<Time> seasonalityTimes,
                          std::vector<Real> seasonalityValues,
                          std::vector<std::string> optionExpiries,
                          std::vector<std::string> optionStrikes,
                          QuantLib::ext::shared_ptr<OptimizationMethod> optimizationMethod,
                          EndCriteria endCriteria,
                          Constraint constraint,
                          BlackCalibrationHelper::CalibrationErrorType calibrationErrorType,
                          bool driftFreeState,
                          bool periodicExtrapolation,
                          Size periodPillars,
                          Real periodLength,
                          std::vector<Real> periodicInitialValues)
        : CommoditySchwartzData(name, currency, calibrationType, optionExpiries, optionStrikes,
                          optimizationMethod, endCriteria, constraint, calibrationErrorType, driftFreeState),
          calibrateSigmaShort_(calibrateSigmaShort), sigmaShortValue_(sigmaShort),
          calibrateSigmaLong_(calibrateSigmaLong), sigmaLongValue_(sigmaLong),
          calibrateRho_(calibrateRho), rhoValue_(rho),
          calibrateKappa_(calibrateKappa), kappaValue_(kappa),
          calibrateSeasonality_(calibrateSeasonality), seasonalityType_(seasonalityType),
          seasonalityTimes_(seasonalityTimes), seasonalityValues_(seasonalityValues),
          periodicExtrapolation_(periodicExtrapolation), periodPillars_(periodPillars),
          periodLength_(periodLength), periodicInitialValues_(periodicInitialValues) {}

inline void CommoditySchwartz2fAndersenData::reset() {
    CommoditySchwartzData::reset();
    calibrateSigmaShort_ = false;
    sigmaShortValue_ = 0.0;
    calibrateSigmaLong_ = false;
    sigmaLongValue_ = 0.0;
    calibrateRho_ = false;
    rhoValue_ = 0.0;
    calibrateKappa_ = false;
    kappaValue_ = 0.0;
    calibrateSeasonality_ = false;
    seasonalityType_ = ParamType::Piecewise;
    seasonalityTimes_ = {};
    seasonalityValues_ = {0.0};
}
} // namespace data
} // namespace ore

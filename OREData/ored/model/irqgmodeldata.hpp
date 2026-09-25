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

/*! \file model/irqgmodeldata.hpp
    \brief QG model data
    \ingroup models
*/

#pragma once

#include <vector>

#include <ql/time/daycounters/actualactual.hpp>
#include <ql/types.hpp>

#include <ored/model/irhwmodeldata.hpp>

#include <ored/configuration/conventions.hpp>
#include <ored/marketdata/market.hpp>
#include <ored/utilities/xmlutils.hpp>

namespace ore {
namespace data {
using namespace QuantLib;

//! QG Model Parameters
/*!
  This class contains the description of a QG interest rate model
  and instructions for how to calibrate it.

  \ingroup models
 */
class QGModelData : public HwModelData {
public:
    //! Default constructor
    QGModelData()
        : HwModelData(), calibrateSigma1_(false), sigma1Type_(ParamType::Constant), calibrateKappa1_(false),
          kappa1Type_(ParamType::Constant), calibrateEta_(false), etaType_(ParamType::Constant), calibrateOmega_(false),
          omegaType_(ParamType::Constant) {
        name_ = "QGModel";
    }

    //! Detailed constructor
    QGModelData(std::string qualifier, CalibrationType calibrationType, bool calibrateSigma, ParamType sigmaType,
                std::vector<Time> sigmaTimes, std::vector<QuantLib::Matrix> sigmaValues, bool calibrateKappa,
                ParamType kappaType, std::vector<Time> kappaTimes, std::vector<QuantLib::Array> kappaValues,
                bool calibrateSigma1, ParamType sigma1Type, std::vector<Time> sigma1Times,
                std::vector<Real> sigma1Values, bool calibrateKappa1, ParamType kappa1Type,
                std::vector<Time> kappa1Times, std::vector<Real> kappa1Values, bool calibrateEta, ParamType etaType,
                std::vector<Time> etaTimes, std::vector<Real> etaValues, bool calibrateOmega, ParamType omegaType,
                std::vector<Time> omegaTimes, std::vector<Real> omegaValues,
                std::vector<std::vector<double>> pcaLoadings = {}, bool calibratePcaSigma0 = false,
                ParamType pcaSigma0Type = ParamType::Constant, std::vector<double> pcaSigma0Times = {},
                std::vector<double> pcaSigma0Values = {}, std::vector<double> pcaSigmaRatios = {},
                std::vector<std::string> optionExpiries = std::vector<std::string>(),
                std::vector<std::string> optionTerms = std::vector<std::string>(),
                std::vector<std::string> optionStrikes = std::vector<std::string>(), Real tStepSize = 0.04,
                Real odeEps = 1E-6, Real odeH1 = 1E-4, Real odeHMin = 0.0, Size swaptionEngineMcSamples = 1 << 13)
        : HwModelData(qualifier, calibrationType, calibrateSigma, sigmaType, sigmaTimes, sigmaValues, calibrateKappa,
                      kappaType, kappaTimes, kappaValues, pcaLoadings, calibratePcaSigma0, pcaSigma0Type,
                      pcaSigma0Times, pcaSigma0Values, pcaSigmaRatios, optionExpiries, optionTerms, optionStrikes),
          calibrateSigma1_(calibrateSigma1), sigma1Type_(sigma1Type), sigma1Times_(std::move(sigma1Times)),
          sigma1Values_(std::move(sigma1Values)), calibrateKappa1_(calibrateKappa1), kappa1Type_(kappa1Type),
          kappa1Times_(std::move(kappa1Times)), kappa1Values_(std::move(kappa1Values)), calibrateEta_(calibrateEta),
          etaType_(etaType), etaTimes_(std::move(etaTimes)), etaValues_(std::move(etaValues)),
          calibrateOmega_(calibrateOmega), omegaType_(omegaType), omegaTimes_(std::move(omegaTimes)),
          omegaValues_(std::move(omegaValues)), tStepSize_(tStepSize), odeEps_(odeEps), odeH1_(odeH1),
          odeHMin_(odeHMin), swaptionEngineMcSamples_(swaptionEngineMcSamples) {
        name_ = "QGModel";
    }

    //! Reset member variables to defaults
    void reset() override;

    //! \name Serialisation
    //@{
    virtual void fromXML(XMLNode* node) override;
    virtual XMLNode* toXML(XMLDocument& doc) const override;
    //@}

    //! \name Setters/Getters
    //@{
    bool& calibrateSigma1() { return calibrateSigma1_; }
    ParamType& sigma1Type() { return sigma1Type_; }
    std::vector<Time>& sigma1Times() { return sigma1Times_; }
    std::vector<Real>& sigma1Values() { return sigma1Values_; }

    bool& calibrateKappa1() { return calibrateKappa1_; }
    ParamType& kappa1Type() { return kappa1Type_; }
    std::vector<Time>& kappa1Times() { return kappa1Times_; }
    std::vector<Real>& kappa1Values() { return kappa1Values_; }

    bool& calibrateEta() { return calibrateEta_; }
    ParamType& etaType() { return etaType_; }
    std::vector<Time>& etaTimes() { return etaTimes_; }
    std::vector<Real>& etaValues() { return etaValues_; }

    bool& calibrateOmega() { return calibrateOmega_; }
    ParamType& omegaType() { return omegaType_; }
    std::vector<Time>& omegaTimes() { return omegaTimes_; }
    std::vector<Real>& omegaValues() { return omegaValues_; }

    Real& tStepSize() { return tStepSize_; }
    Real& odeEps() { return odeEps_; }
    Real& odeH1() { return odeH1_; }
    Real& odeHMin() { return odeHMin_; }
    Size& swaptionEngineMcSamples() { return swaptionEngineMcSamples_; }
    //@}

    //! \name Operators
    //@{
    bool operator==(const QGModelData& rhs) const = default;
    //@}

private:
    bool calibrateSigma1_;
    ParamType sigma1Type_;
    std::vector<Time> sigma1Times_;
    std::vector<QuantLib::Real> sigma1Values_;

    bool calibrateKappa1_;
    ParamType kappa1Type_;
    std::vector<Time> kappa1Times_;
    std::vector<QuantLib::Real> kappa1Values_;

    bool calibrateEta_;
    ParamType etaType_;
    std::vector<Time> etaTimes_;
    std::vector<QuantLib::Real> etaValues_;

    bool calibrateOmega_;
    ParamType omegaType_;
    std::vector<Time> omegaTimes_;
    std::vector<QuantLib::Real> omegaValues_;

    Real tStepSize_ = 0.04;
    Real odeEps_ = 1E-6;
    Real odeH1_ = 1E-4;
    Real odeHMin_ = 0.0;
    Size swaptionEngineMcSamples_ = 1 << 13;
};

} // namespace data
} // namespace ore

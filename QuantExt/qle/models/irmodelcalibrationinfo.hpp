/*
 Copyright (C) 2021 Quaternion Risk Management Ltd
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

/*! \file irmodelcalibrationinfo.hpp
    \brief info data on how a lgm or hw model was calibrated
    \ingroup models
*/

#pragma once

#include <map>
#include <ql/any.hpp>
#include <ql/math/array.hpp>
#include <ql/math/matrix.hpp>
#include <ql/types.hpp>
#include <ql/utilities/null.hpp>
#include <string>
#include <vector>

namespace QuantExt {

using namespace QuantLib;

// shared

struct SwaptionData {
    Real timeToExpiry;
    Real swapLength;
    Real strike;
    Real atmForward;
    Real annuity;
    Real vega;
    Real stdDev;
};

// lgm

struct LgmCalibrationData {
    Real modelTime;
    Real modelVol;
    Real marketVol;
    Real modelValue;
    Real marketValue;
    Real modelAlpha;
    Real modelKappa;
    Real modelHwSigma;
};

struct LgmCalibrationInfo {
    bool valid = false;
    Real rmse = Null<Real>();
    std::vector<SwaptionData> swaptionData;
    std::vector<LgmCalibrationData> lgmCalibrationData;
};

std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const LgmCalibrationInfo& info);

// hw

struct HwCalibrationData {
    Real modelTime;
    Real modelVol;
    Real marketVol;
    Real modelValue;
    Real marketValue;
    Matrix modelSigma;
    Array modelKappa;
};

struct HwCalibrationInfo {
    bool valid = false;
    Real rmse = Null<Real>();
    std::vector<SwaptionData> swaptionData;
    std::vector<HwCalibrationData> hwCalibrationData;
};

// QG

struct QGCalibrationData {
    Real modelTime;
    Real modelVol;
    Real marketVol;
    Real modelValue;
    Real marketValue;
    Matrix modelSigma;
    Array modelKappa;
    Real modelSigma1;
    Real modelKappa1;
    Real modelEta;
    Real modelOmega;
};

struct QGCalibrationInfo {
    bool valid = false;
    Real rmse = Null<Real>();
    std::vector<SwaptionData> swaptionData;
    std::vector<QGCalibrationData> qgCalibrationData;
};

// utility functions

std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const LgmCalibrationInfo& info);
std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const HwCalibrationInfo& info);
std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const QGCalibrationInfo& info);

} // namespace QuantExt

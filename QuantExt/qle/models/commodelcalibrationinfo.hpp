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

/*! \file commodelcalibrationinfo.hpp
    \brief info data on com schwartz nf model with Andersen parametrisation was calibrated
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

struct CommodityOptionData {
    Real timeToExpiry;
    Real strike;
    Real forward;
    Real vega;
    Real stdDev;
};

// Andersen  calibration data
struct CommoditySchwartzNfAndersenCalibrationData {
    Real modelTime;
    Real modelVol;
    Real marketVol;
    Real modelValue;
    Real marketValue;
    Real modelSigmaShort;
    Real modelSigmaLong;
    Real modelCorrelation;
    Array modelSeasonality;
    Real modelKappa;
};

struct CommoditySchwartzNfAndersenCalibrationInfo {
    bool valid = false;
    Real rmse = Null<Real>();
    std::vector<CommodityOptionData> optionData;
    std::vector<CommoditySchwartzNfAndersenCalibrationData> andersenCalibrationData;
};

// utility functions
std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const CommoditySchwartzNfAndersenCalibrationInfo& info);

} // namespace QuantExt

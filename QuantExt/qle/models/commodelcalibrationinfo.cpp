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

#include <qle/models/commodelcalibrationinfo.hpp>

namespace QuantExt {
    using namespace QuantLib;

std::map<std::string, QuantLib::ext::any> getAdditionalResultsMap(const CommoditySchwartzNfAndersenCalibrationInfo& info) {
    std::map<std::string, QuantLib::ext::any> result;
    if (info.valid) {
        result["CommoditySchwartzNfAndersenCalibrationError"] = info.rmse;
        std::vector<Real> timeToExpiry, strike, forward, vega, vols;
        std::vector<Real> modelTime, modelVol, marketVol, modelValue, marketValue;
        
        std::vector<Real> modelSigmaShort;
        std::vector<Real> modelSigmaLong;
        std::vector<Real> modelCorrelation;
        std::vector<Real> modelKappa;
        std::vector<Array> modelSeasonality;

        std::vector<Real> volDiff, valueDiff;
        for (auto const& d : info.optionData) {
            timeToExpiry.push_back(d.timeToExpiry);
            strike.push_back(d.strike);
            forward.push_back(d.forward);
            vega.push_back(d.vega);
            vols.push_back(d.stdDev / std::sqrt(d.timeToExpiry));
        }
        for (auto const& d : info.andersenCalibrationData) {
            modelTime.push_back(d.modelTime);
            modelVol.push_back(d.modelVol);
            marketVol.push_back(d.marketVol);
            modelValue.push_back(d.modelValue);
            marketValue.push_back(d.marketValue);
            
            modelSigmaShort.push_back(d.modelSigmaShort);
            modelSigmaLong.push_back(d.modelSigmaLong);
            modelCorrelation.push_back(d.modelCorrelation);
            modelKappa.push_back(d.modelKappa);
            modelSeasonality.push_back(d.modelSeasonality);

            volDiff.push_back(d.modelVol - d.marketVol);
            valueDiff.push_back(d.modelValue - d.marketValue);
        }
        result["CommoditySchwartzNfAndersenCalibrationBasketExpiryTimes"] = timeToExpiry;
        result["CommoditySchwartzNfAndersenCalibrationBasketStrikes"] = strike;
        result["CommoditySchwartzNfAndersenCalibrationBasketAtmForwards"] = forward;
        result["CommoditySchwartzNfAndersenCalibrationBasketVegas"] = vega;
        result["CommoditySchwartzNfAndersenCalibrationBasketVols"] = vols;
        result["CommoditySchwartzNfAndersenCalibrationTimes"] = modelTime;
        result["CommoditySchwartzNfAndersenCalibrationModelVols"] = modelVol;
        result["CommoditySchwartzNfAndersenCalibrationMarketVols"] = marketVol;
        result["CommoditySchwartzNfAndersenCalibrationModelValues"] = modelValue;
        result["CommoditySchwartzNfAndersenCalibrationMarketValues"] = marketValue;
        result["CommoditySchwartzNfAndersenCalibrationModelSigmaShort"] = modelSigmaShort;
        result["CommoditySchwartzNfAndersenCalibrationModelSigmaLong"] = modelSigmaLong;
        result["CommoditySchwartzNfAndersenCalibrationModelCorrelation"] = modelCorrelation;
        result["CommoditySchwartzNfAndersenCalibrationModelKappa"] = modelKappa;
        result["CommoditySchwartzNfAndersenCalibrationModelSeasonality"] = modelSeasonality;
        result["CommoditySchwartzNfAndersenCalibrationModelMarketVolDiffs"] = volDiff;
        result["CommoditySchwartzNfAndersenCalibrationModelMarketValueDiffs"] = valueDiff;
    }
    return result;
}

} // namespace QuantExt

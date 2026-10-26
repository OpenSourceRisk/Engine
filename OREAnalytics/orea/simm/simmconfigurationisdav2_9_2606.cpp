/*
 Copyright (C) 2026 Quaternion Risk Management Ltd.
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

#include <orea/simm/simmconcentrationisdav2_9_2606.hpp>
#include <orea/simm/simmconfigurationisdav2_9_2606.hpp>
#include <ql/math/matrix.hpp>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/make_shared.hpp>

using QuantLib::InterestRateIndex;
using QuantLib::Matrix;
using QuantLib::Real;
using std::string;
using std::vector;

namespace ore {
namespace analytics {
QuantLib::Size SimmConfiguration_ISDA_V2_9_2606::group(const string& qualifier, const std::map<QuantLib::Size,
                                                  std::set<string>>& categories) const {
    QuantLib::Size result = 0;
    for (const auto& kv : categories) {
        if (kv.second.empty()) {
            result = kv.first;
        } else {
            if (kv.second.count(qualifier) > 0) {
                // Found qualifier in category so return it
                return kv.first;
            }
        }
    }

    // If we get here, result should hold category with empty set
    return result;
}

QuantLib::Real SimmConfiguration_ISDA_V2_9_2606::weight(const CrifRecord::RiskType& rt, QuantLib::ext::optional<string> qualifier,
                                                     QuantLib::ext::optional<std::string> label_1,
                                                     const std::string& calculationCurrency) const {

    if (rt == CrifRecord::RiskType::FX) {
        QL_REQUIRE(calculationCurrency != "", "no calculation currency provided weight");
        QL_REQUIRE(qualifier, "need a qualifier to return a risk weight for the risk type FX");

        QuantLib::Size g1 = group(calculationCurrency, ccyGroups_);
        QuantLib::Size g2 = group(*qualifier, ccyGroups_);
        return rwFX_[g1][g2];
    }

    return SimmConfigurationBase::weight(rt, qualifier, label_1);
}

QuantLib::Real SimmConfiguration_ISDA_V2_9_2606::correlation(const CrifRecord::RiskType& firstRt, const string& firstQualifier,
                                                                              const std::string& firstBucket, const std::string& firstLabel_1,
                                                                              const std::string& firstLabel_2, const CrifRecord::RiskType& secondRt,
                                                                              const std::string& secondQualifier, const std::string& secondBucket,
                                                                              const std::string& secondLabel_1, const std::string& secondLabel_2,
                                                                              const std::string& calculationCurrency) const {

    if (firstRt == CrifRecord::RiskType::FX && secondRt == CrifRecord::RiskType::FX) {
        QL_REQUIRE(calculationCurrency != "", "no calculation currency provided corr");
        QuantLib::Size g = group(calculationCurrency, ccyGroups_);
        QuantLib::Size g1 = group(firstQualifier, ccyGroups_);
        QuantLib::Size g2 = group(secondQualifier, ccyGroups_);
        if (g == 0) {
            return fxRegVolCorrelation_[g1][g2];
        } else if (g == 1) {
            return fxHighVolCorrelation_[g1][g2];
        } else {
            QL_FAIL("FX Volatility group " << g << " not recognized");
        }
    }

    return SimmConfigurationBase::correlation(firstRt, firstQualifier, firstBucket, firstLabel_1, firstLabel_2,
                                              secondRt, secondQualifier, secondBucket, secondLabel_1, secondLabel_2,
                                              calculationCurrency);
}

SimmConfiguration_ISDA_V2_9_2606::SimmConfiguration_ISDA_V2_9_2606(const QuantLib::ext::shared_ptr<SimmBucketMapper>& simmBucketMapper,
                                                         const QuantLib::Size& mporDays, const std::string& name,
                                                         const std::string version)
     : SimmConfigurationBase(simmBucketMapper, name, version, mporDays) {

    // The differences in methodology for 1 Day horizon is described in
    // Standard Initial Margin Model: Technical Paper, ISDA SIMM Governance Forum, Version 10:
    // Section I - Calibration with one-day horizon
    QL_REQUIRE(mporDays_ == 10 || mporDays_ == 1, "SIMM only supports MPOR 10-day or 1-day");

    // Set up the correct concentration threshold getter
    if (mporDays == 10) {
        simmConcentration_ = QuantLib::ext::make_shared<SimmConcentration_ISDA_V2_9_2606>(simmBucketMapper_);
    } else {
        // SIMM:Technical Paper, Section I.4: "The Concentration Risk feature is disabled"
        simmConcentration_ = QuantLib::ext::make_shared<SimmConcentrationBase>();
    }

    // clang-format off

    // Set up the members for this configuration
    // Explanations of all these members are given in the hpp file

    mapBuckets_ = {
        { CrifRecord::RiskType::IRCurve, { "1", "2", "3" } },
        { CrifRecord::RiskType::CreditQ, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "Residual" } },
        { CrifRecord::RiskType::CreditVol, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "Residual" } },
        { CrifRecord::RiskType::CreditNonQ, { "1", "2", "Residual" } },
        { CrifRecord::RiskType::CreditVolNonQ, { "1", "2", "Residual" } },
        { CrifRecord::RiskType::Equity, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "Residual" } },
        { CrifRecord::RiskType::EquityVol, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "Residual" } },
        { CrifRecord::RiskType::Commodity, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "17" } },
        { CrifRecord::RiskType::CommodityVol, { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "17" } }
    };

    mapLabels_1_ = {
        { CrifRecord::RiskType::IRCurve, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } },
        { CrifRecord::RiskType::CreditQ, { "1y", "2y", "3y", "5y", "10y" } },
        { CrifRecord::RiskType::CreditNonQ, { "1y", "2y", "3y", "5y", "10y" } },
        { CrifRecord::RiskType::IRVol, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } },
        { CrifRecord::RiskType::InflationVol, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } },
        { CrifRecord::RiskType::CreditVol, { "1y", "2y", "3y", "5y", "10y" } },
        { CrifRecord::RiskType::CreditVolNonQ, { "1y", "2y", "3y", "5y", "10y" } },
        { CrifRecord::RiskType::EquityVol, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } },
        { CrifRecord::RiskType::CommodityVol, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } },
        { CrifRecord::RiskType::FXVol, { "2w", "1m", "3m", "6m", "1y", "2y", "3y", "5y", "10y", "15y", "20y", "30y" } }
    };

    mapLabels_2_ = {
        { CrifRecord::RiskType::IRCurve, { "OIS", "Libor1m", "Libor3m", "Libor6m", "Libor12m", "Prime", "Municipal" } },
        { CrifRecord::RiskType::CreditQ, { "", "Sec" } }
    };

    // Populate CCY groups that are used for FX correlations and risk weights
    // The groups consists of High Vol Currencies & regular vol currencies
    ccyGroups_ = {
        { 1, { "AMD", "ARS", "BYN", "CDF", "EGP", "ETB", "GHS", "HUF", "IRR", "ISK", "KPW", "KRW", "KZT", "LBP", "LSL", "LYD", "MVR", "MWK", "NAD", "NGN", "PLN", "RWF", "SDG", "SLE", "SRD", "SSP", "SYP", "SZL", "TMT", "TRY", "UAH", "VES", "XCG", "ZAR", "ZMW", "ZWG", "ZWL" } },
        { 0, {  } }
    };

    vector<Real> temp;

    if (mporDays_ == 10) {
        // Risk weights
        temp = {
           7.2,  11.3,
           11.3, 8.4
        };
        rwFX_ = Matrix(2, 2, temp.begin(), temp.end());

        rwRiskType_ = {
            { CrifRecord::RiskType::Inflation, 46 },
            { CrifRecord::RiskType::XCcyBasis, 21 },
            { CrifRecord::RiskType::IRVol, 0.17 },
            { CrifRecord::RiskType::InflationVol, 0.17 },
            { CrifRecord::RiskType::CreditVol, 0.44 },
            { CrifRecord::RiskType::CreditVolNonQ, 0.44 },
            { CrifRecord::RiskType::CommodityVol, 0.35 },
            { CrifRecord::RiskType::FXVol, 0.33 },
            { CrifRecord::RiskType::BaseCorr, 9.7 }
        };

        rwBucket_ = {
            { CrifRecord::RiskType::CreditQ, {
                { {"1", "", ""}, 68 },
                { {"2", "", ""}, 75 },
                { {"3", "", ""}, 75 },
                { {"4", "", ""}, 47 },
                { {"5", "", ""}, 53 },
                { {"6", "", ""}, 44 },
                { {"7", "", ""}, 182 },
                { {"8", "", ""}, 255 },
                { {"9", "", ""}, 130 },
                { {"10", "", ""}, 207 },
                { {"11", "", ""}, 345 },
                { {"12", "", ""}, 200 },
                { {"Residual", "", ""}, 345 },
            }},
            { CrifRecord::RiskType::CreditNonQ, {
                { {"1", "", ""}, 210 },
                { {"2", "", ""}, 2700 },
                { {"Residual", "", ""}, 2700 },
            }},
            { CrifRecord::RiskType::Equity, {
                { {"1", "", ""}, 29 },
                { {"2", "", ""}, 33 },
                { {"3", "", ""}, 32 },
                { {"4", "", ""}, 32 },
                { {"5", "", ""}, 24 },
                { {"6", "", ""}, 26 },
                { {"7", "", ""}, 27 },
                { {"8", "", ""}, 31 },
                { {"9", "", ""}, 35 },
                { {"10", "", ""}, 44 },
                { {"11", "", ""}, 16 },
                { {"12", "", ""}, 16 },
                { {"Residual", "", ""}, 44 },
            }},
            { CrifRecord::RiskType::Commodity, {
                { {"1", "", ""}, 22 },
                { {"2", "", ""}, 23 },
                { {"3", "", ""}, 23 },
                { {"4", "", ""}, 23 },
                { {"5", "", ""}, 27 },
                { {"6", "", ""}, 25 },
                { {"7", "", ""}, 30 },
                { {"8", "", ""}, 32 },
                { {"9", "", ""}, 32 },
                { {"10", "", ""}, 55 },
                { {"11", "", ""}, 20 },
                { {"12", "", ""}, 22 },
                { {"13", "", ""}, 14 },
                { {"14", "", ""}, 17 },
                { {"15", "", ""}, 10 },
                { {"16", "", ""}, 55 },
                { {"17", "", ""}, 16 },
            }},
            { CrifRecord::RiskType::EquityVol, {
                { {"1", "", ""}, 0.29 },
                { {"2", "", ""}, 0.29 },
                { {"3", "", ""}, 0.29 },
                { {"4", "", ""}, 0.29 },
                { {"5", "", ""}, 0.29 },
                { {"6", "", ""}, 0.29 },
                { {"7", "", ""}, 0.29 },
                { {"8", "", ""}, 0.29 },
                { {"9", "", ""}, 0.29 },
                { {"10", "", ""}, 0.29 },
                { {"11", "", ""}, 0.29 },
                { {"12", "", ""}, 0.73 },
                { {"Residual", "", ""}, 0.29 },
            }},
        };

        rwLabel_1_ = {
            { CrifRecord::RiskType::IRCurve, {
                { {"1", "2w", ""}, 100 },
                { {"1", "1m", ""}, 93 },
                { {"1", "3m", ""}, 83 },
                { {"1", "6m", ""}, 68 },
                { {"1", "1y", ""}, 60 },
                { {"1", "2y", ""}, 57 },
                { {"1", "3y", ""}, 54 },
                { {"1", "5y", ""}, 51 },
                { {"1", "10y", ""}, 49 },
                { {"1", "15y", ""}, 51 },
                { {"1", "20y", ""}, 54 },
                { {"1", "30y", ""}, 63 },
                { {"2", "2w", ""}, 21 },
                { {"2", "1m", ""}, 22 },
                { {"2", "3m", ""}, 12 },
                { {"2", "6m", ""}, 11 },
                { {"2", "1y", ""}, 15 },
                { {"2", "2y", ""}, 21 },
                { {"2", "3y", ""}, 23 },
                { {"2", "5y", ""}, 25 },
                { {"2", "10y", ""}, 26 },
                { {"2", "15y", ""}, 24 },
                { {"2", "20y", ""}, 26 },
                { {"2", "30y", ""}, 28 },
                { {"3", "2w", ""}, 306 },
                { {"3", "1m", ""}, 61 },
                { {"3", "3m", ""}, 56 },
                { {"3", "6m", ""}, 74 },
                { {"3", "1y", ""}, 92 },
                { {"3", "2y", ""}, 95 },
                { {"3", "3y", ""}, 96 },
                { {"3", "5y", ""}, 94 },
                { {"3", "10y", ""}, 99 },
                { {"3", "15y", ""}, 95 },
                { {"3", "20y", ""}, 97 },
                { {"3", "30y", ""}, 95 },
            }}
        };

        // Historical volatility ratios
        historicalVolatilityRatios_[CrifRecord::RiskType::EquityVol] = 0.55;
        historicalVolatilityRatios_[CrifRecord::RiskType::CommodityVol] = 0.75;
        historicalVolatilityRatios_[CrifRecord::RiskType::FXVol] = 0.66;
        hvr_ir_ = 0.80;

        // Curvature weights
        curvatureWeights_ = {
            { CrifRecord::RiskType::IRVol, { 0.5,
                                 0.5 * 14.0 / (365.0 / 12.0),
                                 0.5 * 14.0 / (3.0 * 365.0 / 12.0),
                                 0.5 * 14.0 / (6.0 * 365.0 / 12.0),
                                 0.5 * 14.0 / 365.0,
                                 0.5 * 14.0 / (2.0 * 365.0),
                                 0.5 * 14.0 / (3.0 * 365.0),
                                 0.5 * 14.0 / (5.0 * 365.0),
                                 0.5 * 14.0 / (10.0 * 365.0),
                                 0.5 * 14.0 / (15.0 * 365.0),
                                 0.5 * 14.0 / (20.0 * 365.0),
                                 0.5 * 14.0 / (30.0 * 365.0) }
            },
            { CrifRecord::RiskType::CreditVol, { 0.5 * 14.0 / 365.0,
                                     0.5 * 14.0 / (2.0 * 365.0),
                                     0.5 * 14.0 / (3.0 * 365.0),
                                     0.5 * 14.0 / (5.0 * 365.0),
                                     0.5 * 14.0 / (10.0 * 365.0) }
            }
        };
        curvatureWeights_[CrifRecord::RiskType::InflationVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::EquityVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::CommodityVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::FXVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::CreditVolNonQ] = curvatureWeights_[CrifRecord::RiskType::CreditVol];

    } else {
       // SIMM:Technical Paper, Section I.1: "All delta and vega risk weights should be replaced with the values for
       // one-day calibration given in the Calibration Results document."

        // Risk weights
        temp = {
           1.8,  2.6,
           2.6, 2.6
        };
        rwFX_ = Matrix(2, 2, temp.begin(), temp.end());

        rwRiskType_ = {
            { CrifRecord::RiskType::Inflation, 13 },
            { CrifRecord::RiskType::XCcyBasis, 4.6 },
            { CrifRecord::RiskType::IRVol, 0.052 },
            { CrifRecord::RiskType::InflationVol, 0.052 },
            { CrifRecord::RiskType::CreditVol, 0.099 },
            { CrifRecord::RiskType::CreditVolNonQ, 0.099 },
            { CrifRecord::RiskType::CommodityVol, 0.11 },
            { CrifRecord::RiskType::FXVol, 0.083 },
            { CrifRecord::RiskType::BaseCorr, 2.0 }
        };

        rwBucket_ = {
            { CrifRecord::RiskType::CreditQ, {
                { {"1", "", ""}, 18 },
                { {"2", "", ""}, 23 },
                { {"3", "", ""}, 16 },
                { {"4", "", ""}, 12 },
                { {"5", "", ""}, 13 },
                { {"6", "", ""}, 10.0 },
                { {"7", "", ""}, 45 },
                { {"8", "", ""}, 62 },
                { {"9", "", ""}, 32 },
                { {"10", "", ""}, 46 },
                { {"11", "", ""}, 86 },
                { {"12", "", ""}, 53 },
                { {"Residual", "", ""}, 86 },
            }},
            { CrifRecord::RiskType::CreditNonQ, {
                { {"1", "", ""}, 62 },
                { {"2", "", ""}, 570 },
                { {"Residual", "", ""}, 570 },
            }},
            { CrifRecord::RiskType::Equity, {
                { {"1", "", ""}, 8.7 },
                { {"2", "", ""}, 9.4 },
                { {"3", "", ""}, 9.5 },
                { {"4", "", ""}, 9.3 },
                { {"5", "", ""}, 7.8 },
                { {"6", "", ""}, 8.9 },
                { {"7", "", ""}, 9.5 },
                { {"8", "", ""}, 10 },
                { {"9", "", ""}, 9.8 },
                { {"10", "", ""}, 13 },
                { {"11", "", ""}, 5.4 },
                { {"12", "", ""}, 5.4 },
                { {"Residual", "", ""}, 13 },
            }},
            { CrifRecord::RiskType::Commodity, {
                { {"1", "", ""}, 6.8 },
                { {"2", "", ""}, 7.7 },
                { {"3", "", ""}, 7.1 },
                { {"4", "", ""}, 6.7 },
                { {"5", "", ""}, 8.5 },
                { {"6", "", ""}, 8.6 },
                { {"7", "", ""}, 8.9 },
                { {"8", "", ""}, 7.5 },
                { {"9", "", ""}, 9.6 },
                { {"10", "", ""}, 13 },
                { {"11", "", ""}, 6.5 },
                { {"12", "", ""}, 7.2 },
                { {"13", "", ""}, 4.9 },
                { {"14", "", ""}, 4.9 },
                { {"15", "", ""}, 3.2 },
                { {"16", "", ""}, 13 },
                { {"17", "", ""}, 4.9 },
            }},
            { CrifRecord::RiskType::EquityVol, {
                { {"1", "", ""}, 0.074 },
                { {"2", "", ""}, 0.074 },
                { {"3", "", ""}, 0.074 },
                { {"4", "", ""}, 0.074 },
                { {"5", "", ""}, 0.074 },
                { {"6", "", ""}, 0.074 },
                { {"7", "", ""}, 0.074 },
                { {"8", "", ""}, 0.074 },
                { {"9", "", ""}, 0.074 },
                { {"10", "", ""}, 0.074 },
                { {"11", "", ""}, 0.074 },
                { {"12", "", ""}, 0.21 },
                { {"Residual", "", ""}, 0.074 },
            }},
        };

        rwLabel_1_ = {
            { CrifRecord::RiskType::IRCurve, {
                { {"1", "2w", ""}, 16 },
                { {"1", "1m", ""}, 13 },
                { {"1", "3m", ""}, 11 },
                { {"1", "6m", ""}, 12 },
                { {"1", "1y", ""}, 14 },
                { {"1", "2y", ""}, 17 },
                { {"1", "3y", ""}, 18 },
                { {"1", "5y", ""}, 17 },
                { {"1", "10y", ""}, 16 },
                { {"1", "15y", ""}, 16 },
                { {"1", "20y", ""}, 15 },
                { {"1", "30y", ""}, 16 },
                { {"2", "2w", ""}, 3.4 },
                { {"2", "1m", ""}, 3.4 },
                { {"2", "3m", ""}, 2.5 },
                { {"2", "6m", ""}, 2.5 },
                { {"2", "1y", ""}, 4.1 },
                { {"2", "2y", ""}, 5.9 },
                { {"2", "3y", ""}, 7.0 },
                { {"2", "5y", ""}, 7.5 },
                { {"2", "10y", ""}, 9.0 },
                { {"2", "15y", ""}, 9.0 },
                { {"2", "20y", ""}, 9.6 },
                { {"2", "30y", ""}, 11 },
                { {"3", "2w", ""}, 133 },
                { {"3", "1m", ""}, 18 },
                { {"3", "3m", ""}, 11 },
                { {"3", "6m", ""}, 16 },
                { {"3", "1y", ""}, 21 },
                { {"3", "2y", ""}, 25 },
                { {"3", "3y", ""}, 29 },
                { {"3", "5y", ""}, 29 },
                { {"3", "10y", ""}, 30 },
                { {"3", "15y", ""}, 26 },
                { {"3", "20y", ""}, 27 },
                { {"3", "30y", ""}, 25 },
            }}
        };

        // Historical volatility ratios
        historicalVolatilityRatios_[CrifRecord::RiskType::EquityVol] = 0.51;
        historicalVolatilityRatios_[CrifRecord::RiskType::CommodityVol] = 0.73;
        historicalVolatilityRatios_[CrifRecord::RiskType::FXVol] = 0.83;
        hvr_ir_ = 0.82;

        // Curvature weights
        //SIMM:Technical Paper, Section I.3, this 10-day formula for curvature weights is modified
        curvatureWeights_ = {
            { CrifRecord::RiskType::IRVol, { 0.5 / 10.0,
                                 0.5 * 1.40 / (365.0 / 12.0),
                                 0.5 * 1.40 / (3.0 * 365.0 / 12.0),
                                 0.5 * 1.40 / (6.0 * 365.0 / 12.0),
                                 0.5 * 1.40 / 365.0,
                                 0.5 * 1.40 / (2.0 * 365.0),
                                 0.5 * 1.40 / (3.0 * 365.0),
                                 0.5 * 1.40 / (5.0 * 365.0),
                                 0.5 * 1.40 / (10.0 * 365.0),
                                 0.5 * 1.40 / (15.0 * 365.0),
                                 0.5 * 1.40 / (20.0 * 365.0),
                                 0.5 * 1.40 / (30.0 * 365.0) }
            },
            { CrifRecord::RiskType::CreditVol, { 0.5 * 1.40 / 365.0,
                                     0.5 * 1.40 / (2.0 * 365.0),
                                     0.5 * 1.40 / (3.0 * 365.0),
                                     0.5 * 1.40 / (5.0 * 365.0),
                                     0.5 * 1.40 / (10.0 * 365.0) }
            }
        };
        curvatureWeights_[CrifRecord::RiskType::InflationVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::EquityVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::CommodityVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::FXVol] = curvatureWeights_[CrifRecord::RiskType::IRVol];
        curvatureWeights_[CrifRecord::RiskType::CreditVolNonQ] = curvatureWeights_[CrifRecord::RiskType::CreditVol];
    }

    // Valid risk types
    validRiskTypes_ = {
        CrifRecord::RiskType::Commodity,
        CrifRecord::RiskType::CommodityVol,
        CrifRecord::RiskType::CreditNonQ,
        CrifRecord::RiskType::CreditQ,
        CrifRecord::RiskType::CreditVol,
        CrifRecord::RiskType::CreditVolNonQ,
        CrifRecord::RiskType::Equity,
        CrifRecord::RiskType::EquityVol,
        CrifRecord::RiskType::FX,
        CrifRecord::RiskType::FXVol,
        CrifRecord::RiskType::Inflation,
        CrifRecord::RiskType::IRCurve,
        CrifRecord::RiskType::IRVol,
        CrifRecord::RiskType::InflationVol,
        CrifRecord::RiskType::BaseCorr,
        CrifRecord::RiskType::XCcyBasis,
        CrifRecord::RiskType::ProductClassMultiplier,
        CrifRecord::RiskType::AddOnNotionalFactor,
        CrifRecord::RiskType::PV,
        CrifRecord::RiskType::Notional,
        CrifRecord::RiskType::AddOnFixedAmount
    };

    // Risk class correlation matrix
    riskClassCorrelation_ = {
        { {"", "InterestRate", "CreditQualifying"}, 0.05 },
        { {"", "InterestRate", "CreditNonQualifying"}, 0.06 },
        { {"", "InterestRate", "Equity"}, 0.06 },
        { {"", "InterestRate", "Commodity"}, 0.42 },
        { {"", "InterestRate", "FX"}, 0.16 },
        { {"", "CreditQualifying", "InterestRate"}, 0.05 },
        { {"", "CreditQualifying", "CreditNonQualifying"}, 0.61 },
        { {"", "CreditQualifying", "Equity"}, 0.61 },
        { {"", "CreditQualifying", "Commodity"}, 0.23 },
        { {"", "CreditQualifying", "FX"}, 0.27 },
        { {"", "CreditNonQualifying", "InterestRate"}, 0.06 },
        { {"", "CreditNonQualifying", "CreditQualifying"}, 0.61 },
        { {"", "CreditNonQualifying", "Equity"}, 0.44 },
        { {"", "CreditNonQualifying", "Commodity"}, 0.18 },
        { {"", "CreditNonQualifying", "FX"}, 0.16 },
        { {"", "Equity", "InterestRate"}, 0.06 },
        { {"", "Equity", "CreditQualifying"}, 0.61 },
        { {"", "Equity", "CreditNonQualifying"}, 0.44 },
        { {"", "Equity", "Commodity"}, 0.29 },
        { {"", "Equity", "FX"}, 0.27 },
        { {"", "Commodity", "InterestRate"}, 0.42 },
        { {"", "Commodity", "CreditQualifying"}, 0.23 },
        { {"", "Commodity", "CreditNonQualifying"}, 0.18 },
        { {"", "Commodity", "Equity"}, 0.29 },
        { {"", "Commodity", "FX"}, 0.26 },
        { {"", "FX", "InterestRate"}, 0.16 },
        { {"", "FX", "CreditQualifying"}, 0.27 },
        { {"", "FX", "CreditNonQualifying"}, 0.16 },
        { {"", "FX", "Equity"}, 0.27 },
        { {"", "FX", "Commodity"}, 0.26 },
    };

    // FX correlations
    temp = {
        0.50, 0.32,
        0.32, 0.21
    };
    fxRegVolCorrelation_ = Matrix(2, 2, temp.begin(), temp.end());

    temp = {
        0.79, 0.63,
        0.63, 0.50
    };
    fxHighVolCorrelation_ = Matrix(2, 2, temp.begin(), temp.end());

    // Interest rate tenor correlations (i.e. Label1 level correlations)
    intraBucketCorrelation_[CrifRecord::RiskType::IRCurve] = {
        { {"", "2w", "1m"}, 0.72 },
        { {"", "2w", "3m"}, 0.64 },
        { {"", "2w", "6m"}, 0.53 },
        { {"", "2w", "1y"}, 0.38 },
        { {"", "2w", "2y"}, 0.28 },
        { {"", "2w", "3y"}, 0.24 },
        { {"", "2w", "5y"}, 0.20 },
        { {"", "2w", "10y"}, 0.17 },
        { {"", "2w", "15y"}, 0.15 },
        { {"", "2w", "20y"}, 0.13 },
        { {"", "2w", "30y"}, 0.11 },
        { {"", "1m", "2w"}, 0.72 },
        { {"", "1m", "3m"}, 0.82 },
        { {"", "1m", "6m"}, 0.66 },
        { {"", "1m", "1y"}, 0.48 },
        { {"", "1m", "2y"}, 0.36 },
        { {"", "1m", "3y"}, 0.31 },
        { {"", "1m", "5y"}, 0.27 },
        { {"", "1m", "10y"}, 0.22 },
        { {"", "1m", "15y"}, 0.17 },
        { {"", "1m", "20y"}, 0.15 },
        { {"", "1m", "30y"}, 0.13 },
        { {"", "3m", "2w"}, 0.64 },
        { {"", "3m", "1m"}, 0.82 },
        { {"", "3m", "6m"}, 0.89 },
        { {"", "3m", "1y"}, 0.69 },
        { {"", "3m", "2y"}, 0.55 },
        { {"", "3m", "3y"}, 0.49 },
        { {"", "3m", "5y"}, 0.43 },
        { {"", "3m", "10y"}, 0.36 },
        { {"", "3m", "15y"}, 0.30 },
        { {"", "3m", "20y"}, 0.26 },
        { {"", "3m", "30y"}, 0.25 },
        { {"", "6m", "2w"}, 0.53 },
        { {"", "6m", "1m"}, 0.66 },
        { {"", "6m", "3m"}, 0.89 },
        { {"", "6m", "1y"}, 0.85 },
        { {"", "6m", "2y"}, 0.74 },
        { {"", "6m", "3y"}, 0.67 },
        { {"", "6m", "5y"}, 0.60 },
        { {"", "6m", "10y"}, 0.52 },
        { {"", "6m", "15y"}, 0.47 },
        { {"", "6m", "20y"}, 0.44 },
        { {"", "6m", "30y"}, 0.42 },
        { {"", "1y", "2w"}, 0.38 },
        { {"", "1y", "1m"}, 0.48 },
        { {"", "1y", "3m"}, 0.69 },
        { {"", "1y", "6m"}, 0.85 },
        { {"", "1y", "2y"}, 0.95 },
        { {"", "1y", "3y"}, 0.89 },
        { {"", "1y", "5y"}, 0.82 },
        { {"", "1y", "10y"}, 0.73 },
        { {"", "1y", "15y"}, 0.68 },
        { {"", "1y", "20y"}, 0.63 },
        { {"", "1y", "30y"}, 0.61 },
        { {"", "2y", "2w"}, 0.28 },
        { {"", "2y", "1m"}, 0.36 },
        { {"", "2y", "3m"}, 0.55 },
        { {"", "2y", "6m"}, 0.74 },
        { {"", "2y", "1y"}, 0.95 },
        { {"", "2y", "3y"}, 0.96 },
        { {"", "2y", "5y"}, 0.92 },
        { {"", "2y", "10y"}, 0.84 },
        { {"", "2y", "15y"}, 0.79 },
        { {"", "2y", "20y"}, 0.74 },
        { {"", "2y", "30y"}, 0.72 },
        { {"", "3y", "2w"}, 0.24 },
        { {"", "3y", "1m"}, 0.31 },
        { {"", "3y", "3m"}, 0.49 },
        { {"", "3y", "6m"}, 0.67 },
        { {"", "3y", "1y"}, 0.89 },
        { {"", "3y", "2y"}, 0.96 },
        { {"", "3y", "5y"}, 0.97 },
        { {"", "3y", "10y"}, 0.90 },
        { {"", "3y", "15y"}, 0.85 },
        { {"", "3y", "20y"}, 0.80 },
        { {"", "3y", "30y"}, 0.78 },
        { {"", "5y", "2w"}, 0.20 },
        { {"", "5y", "1m"}, 0.27 },
        { {"", "5y", "3m"}, 0.43 },
        { {"", "5y", "6m"}, 0.60 },
        { {"", "5y", "1y"}, 0.82 },
        { {"", "5y", "2y"}, 0.92 },
        { {"", "5y", "3y"}, 0.97 },
        { {"", "5y", "10y"}, 0.96 },
        { {"", "5y", "15y"}, 0.92 },
        { {"", "5y", "20y"}, 0.88 },
        { {"", "5y", "30y"}, 0.86 },
        { {"", "10y", "2w"}, 0.17 },
        { {"", "10y", "1m"}, 0.22 },
        { {"", "10y", "3m"}, 0.36 },
        { {"", "10y", "6m"}, 0.52 },
        { {"", "10y", "1y"}, 0.73 },
        { {"", "10y", "2y"}, 0.84 },
        { {"", "10y", "3y"}, 0.90 },
        { {"", "10y", "5y"}, 0.96 },
        { {"", "10y", "15y"}, 0.98 },
        { {"", "10y", "20y"}, 0.95 },
        { {"", "10y", "30y"}, 0.95 },
        { {"", "15y", "2w"}, 0.15 },
        { {"", "15y", "1m"}, 0.17 },
        { {"", "15y", "3m"}, 0.30 },
        { {"", "15y", "6m"}, 0.47 },
        { {"", "15y", "1y"}, 0.68 },
        { {"", "15y", "2y"}, 0.79 },
        { {"", "15y", "3y"}, 0.85 },
        { {"", "15y", "5y"}, 0.92 },
        { {"", "15y", "10y"}, 0.98 },
        { {"", "15y", "20y"}, 0.98 },
        { {"", "15y", "30y"}, 0.97 },
        { {"", "20y", "2w"}, 0.13 },
        { {"", "20y", "1m"}, 0.15 },
        { {"", "20y", "3m"}, 0.26 },
        { {"", "20y", "6m"}, 0.44 },
        { {"", "20y", "1y"}, 0.63 },
        { {"", "20y", "2y"}, 0.74 },
        { {"", "20y", "3y"}, 0.80 },
        { {"", "20y", "5y"}, 0.88 },
        { {"", "20y", "10y"}, 0.95 },
        { {"", "20y", "15y"}, 0.98 },
        { {"", "20y", "30y"}, 0.99 },
        { {"", "30y", "2w"}, 0.11 },
        { {"", "30y", "1m"}, 0.13 },
        { {"", "30y", "3m"}, 0.25 },
        { {"", "30y", "6m"}, 0.42 },
        { {"", "30y", "1y"}, 0.61 },
        { {"", "30y", "2y"}, 0.72 },
        { {"", "30y", "3y"}, 0.78 },
        { {"", "30y", "5y"}, 0.86 },
        { {"", "30y", "10y"}, 0.95 },
        { {"", "30y", "15y"}, 0.97 },
        { {"", "30y", "20y"}, 0.99 },
    };

    interBucketCorrelation_[CrifRecord::RiskType::CreditQ] = {
        { {"", "1", "2"}, 0.40 },
        { {"", "1", "3"}, 0.40 },
        { {"", "1", "4"}, 0.38 },
        { {"", "1", "5"}, 0.38 },
        { {"", "1", "6"}, 0.38 },
        { {"", "1", "7"}, 0.41 },
        { {"", "1", "8"}, 0.29 },
        { {"", "1", "9"}, 0.35 },
        { {"", "1", "10"}, 0.36 },
        { {"", "1", "11"}, 0.31 },
        { {"", "1", "12"}, 0.36 },
        { {"", "2", "1"}, 0.40 },
        { {"", "2", "3"}, 0.45 },
        { {"", "2", "4"}, 0.44 },
        { {"", "2", "5"}, 0.43 },
        { {"", "2", "6"}, 0.45 },
        { {"", "2", "7"}, 0.41 },
        { {"", "2", "8"}, 0.31 },
        { {"", "2", "9"}, 0.39 },
        { {"", "2", "10"}, 0.40 },
        { {"", "2", "11"}, 0.35 },
        { {"", "2", "12"}, 0.38 },
        { {"", "3", "1"}, 0.40 },
        { {"", "3", "2"}, 0.45 },
        { {"", "3", "4"}, 0.47 },
        { {"", "3", "5"}, 0.46 },
        { {"", "3", "6"}, 0.49 },
        { {"", "3", "7"}, 0.42 },
        { {"", "3", "8"}, 0.31 },
        { {"", "3", "9"}, 0.42 },
        { {"", "3", "10"}, 0.42 },
        { {"", "3", "11"}, 0.37 },
        { {"", "3", "12"}, 0.41 },
        { {"", "4", "1"}, 0.38 },
        { {"", "4", "2"}, 0.44 },
        { {"", "4", "3"}, 0.47 },
        { {"", "4", "5"}, 0.46 },
        { {"", "4", "6"}, 0.50 },
        { {"", "4", "7"}, 0.41 },
        { {"", "4", "8"}, 0.29 },
        { {"", "4", "9"}, 0.40 },
        { {"", "4", "10"}, 0.41 },
        { {"", "4", "11"}, 0.36 },
        { {"", "4", "12"}, 0.40 },
        { {"", "5", "1"}, 0.38 },
        { {"", "5", "2"}, 0.43 },
        { {"", "5", "3"}, 0.46 },
        { {"", "5", "4"}, 0.46 },
        { {"", "5", "6"}, 0.48 },
        { {"", "5", "7"}, 0.40 },
        { {"", "5", "8"}, 0.28 },
        { {"", "5", "9"}, 0.39 },
        { {"", "5", "10"}, 0.39 },
        { {"", "5", "11"}, 0.36 },
        { {"", "5", "12"}, 0.40 },
        { {"", "6", "1"}, 0.38 },
        { {"", "6", "2"}, 0.45 },
        { {"", "6", "3"}, 0.49 },
        { {"", "6", "4"}, 0.50 },
        { {"", "6", "5"}, 0.48 },
        { {"", "6", "7"}, 0.42 },
        { {"", "6", "8"}, 0.29 },
        { {"", "6", "9"}, 0.40 },
        { {"", "6", "10"}, 0.41 },
        { {"", "6", "11"}, 0.37 },
        { {"", "6", "12"}, 0.43 },
        { {"", "7", "1"}, 0.41 },
        { {"", "7", "2"}, 0.41 },
        { {"", "7", "3"}, 0.42 },
        { {"", "7", "4"}, 0.41 },
        { {"", "7", "5"}, 0.40 },
        { {"", "7", "6"}, 0.42 },
        { {"", "7", "8"}, 0.29 },
        { {"", "7", "9"}, 0.37 },
        { {"", "7", "10"}, 0.39 },
        { {"", "7", "11"}, 0.34 },
        { {"", "7", "12"}, 0.36 },
        { {"", "8", "1"}, 0.29 },
        { {"", "8", "2"}, 0.31 },
        { {"", "8", "3"}, 0.31 },
        { {"", "8", "4"}, 0.29 },
        { {"", "8", "5"}, 0.28 },
        { {"", "8", "6"}, 0.29 },
        { {"", "8", "7"}, 0.29 },
        { {"", "8", "9"}, 0.28 },
        { {"", "8", "10"}, 0.28 },
        { {"", "8", "11"}, 0.24 },
        { {"", "8", "12"}, 0.28 },
        { {"", "9", "1"}, 0.35 },
        { {"", "9", "2"}, 0.39 },
        { {"", "9", "3"}, 0.42 },
        { {"", "9", "4"}, 0.40 },
        { {"", "9", "5"}, 0.39 },
        { {"", "9", "6"}, 0.40 },
        { {"", "9", "7"}, 0.37 },
        { {"", "9", "8"}, 0.28 },
        { {"", "9", "10"}, 0.36 },
        { {"", "9", "11"}, 0.32 },
        { {"", "9", "12"}, 0.35 },
        { {"", "10", "1"}, 0.36 },
        { {"", "10", "2"}, 0.40 },
        { {"", "10", "3"}, 0.42 },
        { {"", "10", "4"}, 0.41 },
        { {"", "10", "5"}, 0.39 },
        { {"", "10", "6"}, 0.41 },
        { {"", "10", "7"}, 0.39 },
        { {"", "10", "8"}, 0.28 },
        { {"", "10", "9"}, 0.36 },
        { {"", "10", "11"}, 0.32 },
        { {"", "10", "12"}, 0.39 },
        { {"", "11", "1"}, 0.31 },
        { {"", "11", "2"}, 0.35 },
        { {"", "11", "3"}, 0.37 },
        { {"", "11", "4"}, 0.36 },
        { {"", "11", "5"}, 0.36 },
        { {"", "11", "6"}, 0.37 },
        { {"", "11", "7"}, 0.34 },
        { {"", "11", "8"}, 0.24 },
        { {"", "11", "9"}, 0.32 },
        { {"", "11", "10"}, 0.32 },
        { {"", "11", "12"}, 0.32 },
        { {"", "12", "1"}, 0.36 },
        { {"", "12", "2"}, 0.38 },
        { {"", "12", "3"}, 0.41 },
        { {"", "12", "4"}, 0.40 },
        { {"", "12", "5"}, 0.40 },
        { {"", "12", "6"}, 0.43 },
        { {"", "12", "7"}, 0.36 },
        { {"", "12", "8"}, 0.28 },
        { {"", "12", "9"}, 0.35 },
        { {"", "12", "10"}, 0.39 },
        { {"", "12", "11"}, 0.32 },
    };

    interBucketCorrelation_[CrifRecord::RiskType::Equity] = {
        { {"", "1", "2"}, 0.15 },
        { {"", "1", "3"}, 0.17 },
        { {"", "1", "4"}, 0.15 },
        { {"", "1", "5"}, 0.11 },
        { {"", "1", "6"}, 0.13 },
        { {"", "1", "7"}, 0.13 },
        { {"", "1", "8"}, 0.13 },
        { {"", "1", "9"}, 0.15 },
        { {"", "1", "10"}, 0.10 },
        { {"", "1", "11"}, 0.16 },
        { {"", "1", "12"}, 0.16 },
        { {"", "2", "1"}, 0.15 },
        { {"", "2", "3"}, 0.20 },
        { {"", "2", "4"}, 0.17 },
        { {"", "2", "5"}, 0.11 },
        { {"", "2", "6"}, 0.15 },
        { {"", "2", "7"}, 0.15 },
        { {"", "2", "8"}, 0.15 },
        { {"", "2", "9"}, 0.18 },
        { {"", "2", "10"}, 0.11 },
        { {"", "2", "11"}, 0.18 },
        { {"", "2", "12"}, 0.18 },
        { {"", "3", "1"}, 0.17 },
        { {"", "3", "2"}, 0.20 },
        { {"", "3", "4"}, 0.19 },
        { {"", "3", "5"}, 0.12 },
        { {"", "3", "6"}, 0.16 },
        { {"", "3", "7"}, 0.19 },
        { {"", "3", "8"}, 0.15 },
        { {"", "3", "9"}, 0.20 },
        { {"", "3", "10"}, 0.12 },
        { {"", "3", "11"}, 0.19 },
        { {"", "3", "12"}, 0.19 },
        { {"", "4", "1"}, 0.15 },
        { {"", "4", "2"}, 0.17 },
        { {"", "4", "3"}, 0.19 },
        { {"", "4", "5"}, 0.14 },
        { {"", "4", "6"}, 0.19 },
        { {"", "4", "7"}, 0.18 },
        { {"", "4", "8"}, 0.19 },
        { {"", "4", "9"}, 0.17 },
        { {"", "4", "10"}, 0.15 },
        { {"", "4", "11"}, 0.23 },
        { {"", "4", "12"}, 0.23 },
        { {"", "5", "1"}, 0.11 },
        { {"", "5", "2"}, 0.11 },
        { {"", "5", "3"}, 0.12 },
        { {"", "5", "4"}, 0.14 },
        { {"", "5", "6"}, 0.21 },
        { {"", "5", "7"}, 0.20 },
        { {"", "5", "8"}, 0.22 },
        { {"", "5", "9"}, 0.10 },
        { {"", "5", "10"}, 0.18 },
        { {"", "5", "11"}, 0.25 },
        { {"", "5", "12"}, 0.25 },
        { {"", "6", "1"}, 0.13 },
        { {"", "6", "2"}, 0.15 },
        { {"", "6", "3"}, 0.16 },
        { {"", "6", "4"}, 0.19 },
        { {"", "6", "5"}, 0.21 },
        { {"", "6", "7"}, 0.25 },
        { {"", "6", "8"}, 0.27 },
        { {"", "6", "9"}, 0.14 },
        { {"", "6", "10"}, 0.22 },
        { {"", "6", "11"}, 0.32 },
        { {"", "6", "12"}, 0.32 },
        { {"", "7", "1"}, 0.13 },
        { {"", "7", "2"}, 0.15 },
        { {"", "7", "3"}, 0.19 },
        { {"", "7", "4"}, 0.18 },
        { {"", "7", "5"}, 0.20 },
        { {"", "7", "6"}, 0.25 },
        { {"", "7", "8"}, 0.25 },
        { {"", "7", "9"}, 0.14 },
        { {"", "7", "10"}, 0.21 },
        { {"", "7", "11"}, 0.30 },
        { {"", "7", "12"}, 0.30 },
        { {"", "8", "1"}, 0.13 },
        { {"", "8", "2"}, 0.15 },
        { {"", "8", "3"}, 0.15 },
        { {"", "8", "4"}, 0.19 },
        { {"", "8", "5"}, 0.22 },
        { {"", "8", "6"}, 0.27 },
        { {"", "8", "7"}, 0.25 },
        { {"", "8", "9"}, 0.13 },
        { {"", "8", "10"}, 0.22 },
        { {"", "8", "11"}, 0.33 },
        { {"", "8", "12"}, 0.33 },
        { {"", "9", "1"}, 0.15 },
        { {"", "9", "2"}, 0.18 },
        { {"", "9", "3"}, 0.20 },
        { {"", "9", "4"}, 0.17 },
        { {"", "9", "5"}, 0.10 },
        { {"", "9", "6"}, 0.14 },
        { {"", "9", "7"}, 0.14 },
        { {"", "9", "8"}, 0.13 },
        { {"", "9", "10"}, 0.10 },
        { {"", "9", "11"}, 0.16 },
        { {"", "9", "12"}, 0.16 },
        { {"", "10", "1"}, 0.10 },
        { {"", "10", "2"}, 0.11 },
        { {"", "10", "3"}, 0.12 },
        { {"", "10", "4"}, 0.15 },
        { {"", "10", "5"}, 0.18 },
        { {"", "10", "6"}, 0.22 },
        { {"", "10", "7"}, 0.21 },
        { {"", "10", "8"}, 0.22 },
        { {"", "10", "9"}, 0.10 },
        { {"", "10", "11"}, 0.24 },
        { {"", "10", "12"}, 0.24 },
        { {"", "11", "1"}, 0.16 },
        { {"", "11", "2"}, 0.18 },
        { {"", "11", "3"}, 0.19 },
        { {"", "11", "4"}, 0.23 },
        { {"", "11", "5"}, 0.25 },
        { {"", "11", "6"}, 0.32 },
        { {"", "11", "7"}, 0.30 },
        { {"", "11", "8"}, 0.33 },
        { {"", "11", "9"}, 0.16 },
        { {"", "11", "10"}, 0.24 },
        { {"", "11", "12"}, 0.41 },
        { {"", "12", "1"}, 0.16 },
        { {"", "12", "2"}, 0.18 },
        { {"", "12", "3"}, 0.19 },
        { {"", "12", "4"}, 0.23 },
        { {"", "12", "5"}, 0.25 },
        { {"", "12", "6"}, 0.32 },
        { {"", "12", "7"}, 0.30 },
        { {"", "12", "8"}, 0.33 },
        { {"", "12", "9"}, 0.16 },
        { {"", "12", "10"}, 0.24 },
        { {"", "12", "11"}, 0.41 },
    };

    interBucketCorrelation_[CrifRecord::RiskType::Commodity] = {
        { {"", "1", "2"}, 0.34 },
        { {"", "1", "3"}, 0.29 },
        { {"", "1", "4"}, 0.35 },
        { {"", "1", "5"}, 0.36 },
        { {"", "1", "6"}, 0.19 },
        { {"", "1", "7"}, 0.58 },
        { {"", "1", "8"}, 0.11 },
        { {"", "1", "9"}, 0.34 },
        { {"", "1", "10"}, 0.14 },
        { {"", "1", "11"}, 0.07 },
        { {"", "1", "12"}, 0.08 },
        { {"", "1", "13"}, 0.27 },
        { {"", "1", "14"}, 0.12 },
        { {"", "1", "15"}, 0.01 },
        { {"", "1", "16"}, 0.00 },
        { {"", "1", "17"}, 0.22 },
        { {"", "2", "1"}, 0.34 },
        { {"", "2", "3"}, 0.94 },
        { {"", "2", "4"}, 0.93 },
        { {"", "2", "5"}, 0.90 },
        { {"", "2", "6"}, 0.20 },
        { {"", "2", "7"}, 0.36 },
        { {"", "2", "8"}, 0.14 },
        { {"", "2", "9"}, 0.16 },
        { {"", "2", "10"}, 0.14 },
        { {"", "2", "11"}, 0.39 },
        { {"", "2", "12"}, 0.24 },
        { {"", "2", "13"}, 0.35 },
        { {"", "2", "14"}, 0.20 },
        { {"", "2", "15"}, 0.14 },
        { {"", "2", "16"}, 0.00 },
        { {"", "2", "17"}, 0.60 },
        { {"", "3", "1"}, 0.29 },
        { {"", "3", "2"}, 0.94 },
        { {"", "3", "4"}, 0.92 },
        { {"", "3", "5"}, 0.87 },
        { {"", "3", "6"}, 0.16 },
        { {"", "3", "7"}, 0.35 },
        { {"", "3", "8"}, 0.11 },
        { {"", "3", "9"}, 0.13 },
        { {"", "3", "10"}, 0.17 },
        { {"", "3", "11"}, 0.38 },
        { {"", "3", "12"}, 0.22 },
        { {"", "3", "13"}, 0.36 },
        { {"", "3", "14"}, 0.22 },
        { {"", "3", "15"}, 0.12 },
        { {"", "3", "16"}, 0.00 },
        { {"", "3", "17"}, 0.62 },
        { {"", "4", "1"}, 0.35 },
        { {"", "4", "2"}, 0.93 },
        { {"", "4", "3"}, 0.92 },
        { {"", "4", "5"}, 0.84 },
        { {"", "4", "6"}, 0.25 },
        { {"", "4", "7"}, 0.38 },
        { {"", "4", "8"}, 0.18 },
        { {"", "4", "9"}, 0.17 },
        { {"", "4", "10"}, 0.17 },
        { {"", "4", "11"}, 0.35 },
        { {"", "4", "12"}, 0.21 },
        { {"", "4", "13"}, 0.36 },
        { {"", "4", "14"}, 0.18 },
        { {"", "4", "15"}, 0.10 },
        { {"", "4", "16"}, 0.00 },
        { {"", "4", "17"}, 0.61 },
        { {"", "5", "1"}, 0.36 },
        { {"", "5", "2"}, 0.90 },
        { {"", "5", "3"}, 0.87 },
        { {"", "5", "4"}, 0.84 },
        { {"", "5", "6"}, 0.13 },
        { {"", "5", "7"}, 0.41 },
        { {"", "5", "8"}, 0.12 },
        { {"", "5", "9"}, 0.17 },
        { {"", "5", "10"}, 0.17 },
        { {"", "5", "11"}, 0.39 },
        { {"", "5", "12"}, 0.24 },
        { {"", "5", "13"}, 0.35 },
        { {"", "5", "14"}, 0.21 },
        { {"", "5", "15"}, 0.12 },
        { {"", "5", "16"}, 0.00 },
        { {"", "5", "17"}, 0.59 },
        { {"", "6", "1"}, 0.19 },
        { {"", "6", "2"}, 0.20 },
        { {"", "6", "3"}, 0.16 },
        { {"", "6", "4"}, 0.25 },
        { {"", "6", "5"}, 0.13 },
        { {"", "6", "7"}, 0.28 },
        { {"", "6", "8"}, 0.57 },
        { {"", "6", "9"}, 0.13 },
        { {"", "6", "10"}, 0.05 },
        { {"", "6", "11"}, 0.19 },
        { {"", "6", "12"}, 0.10 },
        { {"", "6", "13"}, 0.17 },
        { {"", "6", "14"}, 0.01 },
        { {"", "6", "15"}, 0.05 },
        { {"", "6", "16"}, 0.00 },
        { {"", "6", "17"}, 0.25 },
        { {"", "7", "1"}, 0.58 },
        { {"", "7", "2"}, 0.36 },
        { {"", "7", "3"}, 0.35 },
        { {"", "7", "4"}, 0.38 },
        { {"", "7", "5"}, 0.41 },
        { {"", "7", "6"}, 0.28 },
        { {"", "7", "8"}, 0.17 },
        { {"", "7", "9"}, 0.52 },
        { {"", "7", "10"}, 0.03 },
        { {"", "7", "11"}, 0.07 },
        { {"", "7", "12"}, 0.10 },
        { {"", "7", "13"}, 0.28 },
        { {"", "7", "14"}, 0.14 },
        { {"", "7", "15"}, 0.02 },
        { {"", "7", "16"}, 0.00 },
        { {"", "7", "17"}, 0.34 },
        { {"", "8", "1"}, 0.11 },
        { {"", "8", "2"}, 0.14 },
        { {"", "8", "3"}, 0.11 },
        { {"", "8", "4"}, 0.18 },
        { {"", "8", "5"}, 0.12 },
        { {"", "8", "6"}, 0.57 },
        { {"", "8", "7"}, 0.17 },
        { {"", "8", "9"}, 0.14 },
        { {"", "8", "10"}, 0.01 },
        { {"", "8", "11"}, 0.13 },
        { {"", "8", "12"}, 0.03 },
        { {"", "8", "13"}, 0.12 },
        { {"", "8", "14"}, 0.04 },
        { {"", "8", "15"}, 0.00 },
        { {"", "8", "16"}, 0.00 },
        { {"", "8", "17"}, 0.21 },
        { {"", "9", "1"}, 0.34 },
        { {"", "9", "2"}, 0.16 },
        { {"", "9", "3"}, 0.13 },
        { {"", "9", "4"}, 0.17 },
        { {"", "9", "5"}, 0.17 },
        { {"", "9", "6"}, 0.13 },
        { {"", "9", "7"}, 0.52 },
        { {"", "9", "8"}, 0.14 },
        { {"", "9", "10"}, 0.00 },
        { {"", "9", "11"}, 0.13 },
        { {"", "9", "12"}, 0.07 },
        { {"", "9", "13"}, 0.16 },
        { {"", "9", "14"}, 0.07 },
        { {"", "9", "15"}, 0.02 },
        { {"", "9", "16"}, 0.00 },
        { {"", "9", "17"}, 0.17 },
        { {"", "10", "1"}, 0.14 },
        { {"", "10", "2"}, 0.14 },
        { {"", "10", "3"}, 0.17 },
        { {"", "10", "4"}, 0.17 },
        { {"", "10", "5"}, 0.17 },
        { {"", "10", "6"}, 0.05 },
        { {"", "10", "7"}, 0.03 },
        { {"", "10", "8"}, 0.01 },
        { {"", "10", "9"}, 0.00 },
        { {"", "10", "11"}, 0.16 },
        { {"", "10", "12"}, 0.16 },
        { {"", "10", "13"}, 0.10 },
        { {"", "10", "14"}, 0.07 },
        { {"", "10", "15"}, 0.02 },
        { {"", "10", "16"}, 0.00 },
        { {"", "10", "17"}, 0.12 },
        { {"", "11", "1"}, 0.07 },
        { {"", "11", "2"}, 0.39 },
        { {"", "11", "3"}, 0.38 },
        { {"", "11", "4"}, 0.35 },
        { {"", "11", "5"}, 0.39 },
        { {"", "11", "6"}, 0.19 },
        { {"", "11", "7"}, 0.07 },
        { {"", "11", "8"}, 0.13 },
        { {"", "11", "9"}, 0.13 },
        { {"", "11", "10"}, 0.16 },
        { {"", "11", "12"}, 0.40 },
        { {"", "11", "13"}, 0.25 },
        { {"", "11", "14"}, 0.18 },
        { {"", "11", "15"}, 0.16 },
        { {"", "11", "16"}, 0.00 },
        { {"", "11", "17"}, 0.38 },
        { {"", "12", "1"}, 0.08 },
        { {"", "12", "2"}, 0.24 },
        { {"", "12", "3"}, 0.22 },
        { {"", "12", "4"}, 0.21 },
        { {"", "12", "5"}, 0.24 },
        { {"", "12", "6"}, 0.10 },
        { {"", "12", "7"}, 0.10 },
        { {"", "12", "8"}, 0.03 },
        { {"", "12", "9"}, 0.07 },
        { {"", "12", "10"}, 0.16 },
        { {"", "12", "11"}, 0.40 },
        { {"", "12", "13"}, 0.19 },
        { {"", "12", "14"}, 0.17 },
        { {"", "12", "15"}, 0.16 },
        { {"", "12", "16"}, 0.00 },
        { {"", "12", "17"}, 0.22 },
        { {"", "13", "1"}, 0.27 },
        { {"", "13", "2"}, 0.35 },
        { {"", "13", "3"}, 0.36 },
        { {"", "13", "4"}, 0.36 },
        { {"", "13", "5"}, 0.35 },
        { {"", "13", "6"}, 0.17 },
        { {"", "13", "7"}, 0.28 },
        { {"", "13", "8"}, 0.12 },
        { {"", "13", "9"}, 0.16 },
        { {"", "13", "10"}, 0.10 },
        { {"", "13", "11"}, 0.25 },
        { {"", "13", "12"}, 0.19 },
        { {"", "13", "14"}, 0.18 },
        { {"", "13", "15"}, 0.08 },
        { {"", "13", "16"}, 0.00 },
        { {"", "13", "17"}, 0.35 },
        { {"", "14", "1"}, 0.12 },
        { {"", "14", "2"}, 0.20 },
        { {"", "14", "3"}, 0.22 },
        { {"", "14", "4"}, 0.18 },
        { {"", "14", "5"}, 0.21 },
        { {"", "14", "6"}, 0.01 },
        { {"", "14", "7"}, 0.14 },
        { {"", "14", "8"}, 0.04 },
        { {"", "14", "9"}, 0.07 },
        { {"", "14", "10"}, 0.07 },
        { {"", "14", "11"}, 0.18 },
        { {"", "14", "12"}, 0.17 },
        { {"", "14", "13"}, 0.18 },
        { {"", "14", "15"}, 0.12 },
        { {"", "14", "16"}, 0.00 },
        { {"", "14", "17"}, 0.19 },
        { {"", "15", "1"}, 0.01 },
        { {"", "15", "2"}, 0.14 },
        { {"", "15", "3"}, 0.12 },
        { {"", "15", "4"}, 0.10 },
        { {"", "15", "5"}, 0.12 },
        { {"", "15", "6"}, 0.05 },
        { {"", "15", "7"}, 0.02 },
        { {"", "15", "8"}, 0.00 },
        { {"", "15", "9"}, 0.02 },
        { {"", "15", "10"}, 0.02 },
        { {"", "15", "11"}, 0.16 },
        { {"", "15", "12"}, 0.16 },
        { {"", "15", "13"}, 0.08 },
        { {"", "15", "14"}, 0.12 },
        { {"", "15", "16"}, 0.00 },
        { {"", "15", "17"}, 0.14 },
        { {"", "16", "1"}, 0.00 },
        { {"", "16", "2"}, 0.00 },
        { {"", "16", "3"}, 0.00 },
        { {"", "16", "4"}, 0.00 },
        { {"", "16", "5"}, 0.00 },
        { {"", "16", "6"}, 0.00 },
        { {"", "16", "7"}, 0.00 },
        { {"", "16", "8"}, 0.00 },
        { {"", "16", "9"}, 0.00 },
        { {"", "16", "10"}, 0.00 },
        { {"", "16", "11"}, 0.00 },
        { {"", "16", "12"}, 0.00 },
        { {"", "16", "13"}, 0.00 },
        { {"", "16", "14"}, 0.00 },
        { {"", "16", "15"}, 0.00 },
        { {"", "16", "17"}, 0.00 },
        { {"", "17", "1"}, 0.22 },
        { {"", "17", "2"}, 0.60 },
        { {"", "17", "3"}, 0.62 },
        { {"", "17", "4"}, 0.61 },
        { {"", "17", "5"}, 0.59 },
        { {"", "17", "6"}, 0.25 },
        { {"", "17", "7"}, 0.34 },
        { {"", "17", "8"}, 0.21 },
        { {"", "17", "9"}, 0.17 },
        { {"", "17", "10"}, 0.12 },
        { {"", "17", "11"}, 0.38 },
        { {"", "17", "12"}, 0.22 },
        { {"", "17", "13"}, 0.35 },
        { {"", "17", "14"}, 0.19 },
        { {"", "17", "15"}, 0.14 },
        { {"", "17", "16"}, 0.00 },
    };

    // Equity intra-bucket correlations (exclude Residual and deal with it in the method - it is 0%) - changed
    intraBucketCorrelation_[CrifRecord::RiskType::Equity] = {
        { {"1", "", ""}, 0.14 },
        { {"2", "", ""}, 0.18 },
        { {"3", "", ""}, 0.26 },
        { {"4", "", ""}, 0.20 },
        { {"5", "", ""}, 0.19 },
        { {"6", "", ""}, 0.27 },
        { {"7", "", ""}, 0.28 },
        { {"8", "", ""}, 0.30 },
        { {"9", "", ""}, 0.20 },
        { {"10", "", ""}, 0.20 },
        { {"11", "", ""}, 0.41 },
        { {"12", "", ""}, 0.41 },
        { {"Residual", "", ""}, 0.00 },
    };

    // Commodity intra-bucket correlations
    intraBucketCorrelation_[CrifRecord::RiskType::Commodity] = {
        { {"1", "", ""}, 0.76 },
        { {"2", "", ""}, 0.96 },
        { {"3", "", ""}, 0.98 },
        { {"4", "", ""}, 0.98 },
        { {"5", "", ""}, 0.98 },
        { {"6", "", ""}, 0.92 },
        { {"7", "", ""}, 0.92 },
        { {"8", "", ""}, 0.40 },
        { {"9", "", ""}, 0.59 },
        { {"10", "", ""}, 0.56 },
        { {"11", "", ""}, 0.62 },
        { {"12", "", ""}, 0.71 },
        { {"13", "", ""}, 0.62 },
        { {"14", "", ""}, 0.18 },
        { {"15", "", ""}, 0.20 },
        { {"16", "", ""}, 0.00 },
        { {"17", "", ""}, 0.31 },
    };

    // Initialise the single, ad-hoc type, correlations
    xccyCorr_ = -0.09;
    infCorr_ = 0.44;
    infVolCorr_ = 0.44;
    irSubCurveCorr_ = 0.972;
    irInterCurrencyCorr_ = 0.30;
    crqResidualIntraCorr_ = 0.50;
    crqSameIntraCorr_ = 0.92;
    crqDiffIntraCorr_ = 0.45;
    crnqResidualIntraCorr_ = 0.50;
    crnqSameIntraCorr_ = 0.85;
    crnqDiffIntraCorr_ = 0.50;
    crnqInterCorr_ = 0.78;
    fxCorr_ = 0.50;
    basecorrCorr_ = 0.12;

    // clang-format on
}

/* The CurvatureMargin must be multiplied by a scale factor of HVR(IR)^{-2}, where HVR(IR)
is the historical volatility ratio for the interest-rate risk class (see page 8 section 11(d)
of the ISDA-SIMM-v2.9+2606 documentation).
*/
QuantLib::Real SimmConfiguration_ISDA_V2_9_2606::curvatureMarginScaling() const { return std::pow(hvr_ir_, -2.0); }

void SimmConfiguration_ISDA_V2_9_2606::addLabels2(const CrifRecord::RiskType& rt, const string& label_2) {
    // Call the shared implementation
    SimmConfigurationBase::addLabels2Impl(rt, label_2);
}

string SimmConfiguration_ISDA_V2_9_2606::label2(const QuantLib::ext::shared_ptr<InterestRateIndex>& irIndex) const {
    // Special for BMA
    if (boost::algorithm::starts_with(irIndex->name(), "BMA")) {
        return "Municipal";
    }

    // Otherwise pass off to base class
    return SimmConfigurationBase::label2(irIndex);
}

} // namespace analytics
} // namespace ore

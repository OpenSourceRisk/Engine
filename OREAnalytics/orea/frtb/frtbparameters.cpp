/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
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

#include <ored/utilities/basicparsers.hpp>
#include <boost/algorithm/string.hpp>
#include <boost/assign.hpp>
#include <boost/bimap.hpp>
#include <ored/utilities/to_string.hpp>
#include <orea/frtb//frtbparameters.hpp>

namespace ore {
namespace analytics {

using namespace ore::data;
using namespace std;

// Following bimaps ease the conversion from enum to string and back
// It also puts in one place a mapping from string to enum value

// custom comparator for bimaps
struct string_cmp {
    bool operator()(const string& lhs, const string& rhs) const {
        return ((boost::to_lower_copy(lhs)) < (boost::to_lower_copy(rhs)));
    }
};

// Ease the notation below
template <typename T> using bm = boost::bimap<T, boost::bimaps::set_of<std::string, string_cmp>>;

// clang-format off

const bm<FrtbParameters::RiskClass> riskClassMap =
    boost::assign::list_of<bm<FrtbParameters::RiskClass>::value_type>
    (FrtbParameters::RiskClass::Commodity, "Commodity")
    (FrtbParameters::RiskClass::Equity, "Equity")
    (FrtbParameters::RiskClass::FX, "FX")
    (FrtbParameters::RiskClass::GIRR, "GIRR")
    (FrtbParameters::RiskClass::CSRCorrCTP,"CSRCorrCTP")
    (FrtbParameters::RiskClass::CSRNonCorrNonCRT, "CSRNonCorrNonCRT")
    (FrtbParameters::RiskClass::CSRNonSec, "CSRNonSec")
    (FrtbParameters::RiskClass::DRCNonSec, "DRCNonSec")
    (FrtbParameters::RiskClass::DRCSecNonCTP, "DRCSecNonCTP")
    (FrtbParameters::RiskClass::DRCSecCTP, "DRCSecCTP")
    (FrtbParameters::RiskClass::RRAO_1_PERCENT, "RRAO_1_PERCENT")
    (FrtbParameters::RiskClass::RRAO_01_PERCENT, "RRAO_01_PERCENT")
    (FrtbParameters::RiskClass::Empty, "")
    (FrtbParameters::RiskClass::TOTAL, "Total");

const bm<FrtbParameters::CapitalRequirement> capitalRequirementMap =
    boost::assign::list_of<bm<FrtbParameters::CapitalRequirement>::value_type>
    (FrtbParameters::CapitalRequirement::Delta, "Delta")
    (FrtbParameters::CapitalRequirement::Vega, "Vega")
    (FrtbParameters::CapitalRequirement::Curvature, "Curvature")
    (FrtbParameters::CapitalRequirement::DRC, "DRC")
    (FrtbParameters::CapitalRequirement::RRAO, "RRAO")
    (FrtbParameters::CapitalRequirement::Empty, "")
    (FrtbParameters::CapitalRequirement::TOTAL, "Total");

typedef std::pair<FrtbParameters::RiskClass, FrtbParameters::CapitalRequirement> RiskClassCapRequirmentPair;

struct FrtbRiskTypeTag{};
struct RiskClassCapitalRequirementPairTag{};
struct RiskClassCapitalRequirementPairComp {
    bool operator()(const RiskClassCapRequirmentPair& lhs, const RiskClassCapRequirmentPair& rhs) const {
        if ((lhs.first < rhs.first) || (lhs.first == rhs.first && lhs.second < rhs.second)){
            return true;
        } else {
            return false;
        }
    }
};

typedef boost::bimap<
    boost::bimaps::tagged<CrifRecord::RiskType, FrtbRiskTypeTag>,
    boost::bimaps::set_of<boost::bimaps::tagged<RiskClassCapRequirmentPair, RiskClassCapitalRequirementPairTag>, RiskClassCapitalRequirementPairComp>
    > riskTypeToRiskClassCapReqMap;

const riskTypeToRiskClassCapReqMap riskTypeToClassCapitalRequirement = boost::assign::list_of<riskTypeToRiskClassCapReqMap::value_type>
    (CrifRecord::RiskType::GIRR_DELTA,std::make_pair(FrtbParameters::RiskClass::GIRR, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::GIRR_VEGA, std::make_pair(FrtbParameters::RiskClass::GIRR, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::GIRR_CURV, std::make_pair(FrtbParameters::RiskClass::GIRR, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::FX_DELTA, std::make_pair(FrtbParameters::RiskClass::FX, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::FX_VEGA, std::make_pair(FrtbParameters::RiskClass::FX, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::FX_CURV, std::make_pair(FrtbParameters::RiskClass::FX, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::COMM_DELTA, std::make_pair(FrtbParameters::RiskClass::Commodity, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::COMM_VEGA, std::make_pair(FrtbParameters::RiskClass::Commodity, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::COMM_CURV, std::make_pair(FrtbParameters::RiskClass::Commodity, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::EQ_DELTA, std::make_pair(FrtbParameters::RiskClass::Equity, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::EQ_VEGA, std::make_pair(FrtbParameters::RiskClass::Equity, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::EQ_CURV, std::make_pair(FrtbParameters::RiskClass::Equity, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::CSR_NS_DELTA, std::make_pair(FrtbParameters::RiskClass::CSRNonSec, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::CSR_NS_VEGA, std::make_pair(FrtbParameters::RiskClass::CSRNonSec, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::CSR_NS_CURV, std::make_pair(FrtbParameters::RiskClass::CSRNonSec, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::CSR_SNC_DELTA, std::make_pair(FrtbParameters::RiskClass::CSRNonCorrNonCRT, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::CSR_SNC_VEGA, std::make_pair(FrtbParameters::RiskClass::CSRNonCorrNonCRT, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::CSR_SNC_CURV, std::make_pair(FrtbParameters::RiskClass::CSRNonCorrNonCRT, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::CSR_SC_DELTA, std::make_pair(FrtbParameters::RiskClass::CSRCorrCTP, FrtbParameters::CapitalRequirement::Delta))
    (CrifRecord::RiskType::CSR_SC_VEGA, std::make_pair(FrtbParameters::RiskClass::CSRCorrCTP, FrtbParameters::CapitalRequirement::Vega))
    (CrifRecord::RiskType::CSR_SC_CURV, std::make_pair(FrtbParameters::RiskClass::CSRCorrCTP, FrtbParameters::CapitalRequirement::Curvature))
    (CrifRecord::RiskType::DRC_NS, std::make_pair(FrtbParameters::RiskClass::DRCNonSec, FrtbParameters::CapitalRequirement::DRC))
    (CrifRecord::RiskType::DRC_SNC, std::make_pair(FrtbParameters::RiskClass::DRCSecNonCTP, FrtbParameters::CapitalRequirement::DRC))
    (CrifRecord::RiskType::DRC_SC, std::make_pair(FrtbParameters::RiskClass::DRCSecCTP, FrtbParameters::CapitalRequirement::DRC))
    (CrifRecord::RiskType::RRAO_1_PERCENT, std::make_pair(FrtbParameters::RiskClass::RRAO_1_PERCENT, FrtbParameters::CapitalRequirement::RRAO))
    (CrifRecord::RiskType::RRAO_01_PERCENT, std::make_pair(FrtbParameters::RiskClass::RRAO_01_PERCENT, FrtbParameters::CapitalRequirement::RRAO))
    ;

// clang-format on

ostream& operator<<(ostream& out, const FrtbParameters::RiskClass rc) {
    QL_REQUIRE(riskClassMap.left.count(rc) > 0,
               "RiskType class (" << static_cast<int>(rc) << ") not a valid FrtbParameters::RiskClass");
    return out << riskClassMap.left.at(rc);
}

ostream& operator<<(ostream& out, const FrtbParameters::CapitalRequirement capReq) {
    QL_REQUIRE(capitalRequirementMap.left.count(capReq) > 0,
               "RiskType class (" << static_cast<int>(capReq) << ") not a valid FrtbParameters::CapitalRequirement");
    return out << capitalRequirementMap.left.at(capReq);
}

ostream& operator<<(std::ostream& os, const ore::analytics::FrtbParameters::CorrelationScenario scenario) {
    if (scenario == ore::analytics::FrtbParameters::CorrelationScenario::Low) {
        return os << "Low";
    } else if (scenario == ore::analytics::FrtbParameters::CorrelationScenario::Medium) {
        return os << "Medium";
    } else if (scenario == ore::analytics::FrtbParameters::CorrelationScenario::High) {
        return os << "High";
    } else if (scenario == ore::analytics::FrtbParameters::CorrelationScenario::Empty) {
        return os << "";
    } else if (scenario == ore::analytics::FrtbParameters::CorrelationScenario::TOTAL) {
        return os << "Maximum";
    } else {
        QL_FAIL("Do not recognise FrtbCorrelationScenario " << static_cast<int>(scenario));
    }
}

std::pair<FrtbParameters::RiskClass, FrtbParameters::CapitalRequirement>
riskTypeToRiskClassAndCapitalReq(CrifRecord::RiskType rt) {
    QL_REQUIRE(riskTypeToClassCapitalRequirement.by<FrtbRiskTypeTag>().count(rt) == 1, "No mapping found for " << rt);
    return riskTypeToClassCapitalRequirement.by<FrtbRiskTypeTag>().at(rt);
}

CrifRecord::RiskType riskTypeFromRiskClassAndCapitalRequirement(FrtbParameters::RiskClass rc,
                                                                FrtbParameters::CapitalRequirement capReq) {
    auto key = make_pair(rc, capReq);
    QL_REQUIRE(riskTypeToClassCapitalRequirement.by<RiskClassCapitalRequirementPairTag>().count(key) == 1,
               "No mapping found for " << rc << ", " << capReq);
    return riskTypeToClassCapitalRequirement.by<RiskClassCapitalRequirementPairTag>().at(key);
}

const std::vector<FrtbParameters::CorrelationScenario> FrtbParameters::requiredScenarios = {
    FrtbParameters::CorrelationScenario::Low, FrtbParameters::CorrelationScenario::Medium,
    FrtbParameters::CorrelationScenario::High};

const std::vector<FrtbParameters::RiskClass> FrtbParameters::riskClasses = {
    RiskClass::GIRR,      RiskClass::CSRNonSec, RiskClass::CSRNonCorrNonCRT, RiskClass::CSRCorrCTP, RiskClass::Equity,         RiskClass::Commodity,
    RiskClass::FX};
const std::vector<FrtbParameters::CapitalRequirement> FrtbParameters::capitalRequirements = {
    CapitalRequirement::Delta, CapitalRequirement::Curvature, CapitalRequirement::Vega};

const std::vector<std::string> FrtbParameters::GIRRBucketLabels = {"0.25", "0.5", "1",  "2",  "3",
                                                                   "5",    "10",  "15", "20", "30"};
const std::vector<std::string> FrtbParameters::EquityBucketLabels = {"1", "2", "3",  "4",  "5",  "6", "7",
                                                                     "8", "9", "10", "11", "12", "13"};

FrtbCorrelationParameters::FrtbCorrelationParameters(FrtbParameters::RegulationParameters regulationParameters)
    : regulationParameters_(regulationParameters) {

    // No validation needed - enum is type-safe

    // IntraBucketCorrelations
    for (QuantLib::Size i = 0; i < 10; i++) {
        for (QuantLib::Size j = 0; j < 10; j++) {
            auto t1 = parseReal(FrtbParameters::GIRRBucketLabels[i]);
            auto t2 = parseReal(FrtbParameters::GIRRBucketLabels[j]);
            intraBucketCorrelationsGIRR_[FrtbParameters::GIRRBucketLabels[i]][FrtbParameters::GIRRBucketLabels[j]] =
                std::max(std::exp(-0.03 * fabs(t1 - t2) / std::min(t1, t2)), 0.4);
        }
    }

    intraBucketCorrelationsCommodity_ = {// MAR 21.83
                                         {"1", 0.55}, {"2", 0.95}, {"3", 0.40}, {"4", 0.80},  {"5", 0.60}, {"6", 0.65},
                                         {"7", 0.55}, {"8", 0.45}, {"9", 0.15}, {"10", 0.40}, {"11", 0.15}};

    intraBucketCorrelationsEquity_ = {
        // MAR 21.78
        {"1", 0.15},  {"2", 0.15}, {"3", 0.15},  {"4", 0.15},   {"5", 0.25},  {"6", 0.25},
        {"7", 0.25},  {"8", 0.25}, {"9", 0.075}, {"10", 0.125}, {"11", 0.00}, // JOB - need to check on this - MAR 21.79
        {"12", 0.80}, {"13", 0.80}};

    // Across Bucket Correlation
    crossBucketCorrelations_[FrtbParameters::RiskClass::GIRR] = 0.5;      // MAR 21.50
    crossBucketCorrelations_[FrtbParameters::RiskClass::FX] = 0.6;        // MAR 21.89
    crossBucketCorrelations_[FrtbParameters::RiskClass::Commodity] = 0.2; // MAR 21.85

    // Equity - Across Bucket Correlations

    vector<QuantLib::Real> tempEqVect = {
        // MAR 21.80
        // 1     2     3     4     5     6     7     8     9    10   11    12    13
        0.0,  15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 1
        15.0, 0.0,  15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 2
        15.0, 15.0, 0.0,  15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 3
        15.0, 15.0, 15.0, 0.0,  15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 4
        15.0, 15.0, 15.0, 15.0, 0.0,  15.0, 15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 5
        15.0, 15.0, 15.0, 15.0, 15.0, 0.0,  15.0, 15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 6
        15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0,  15.0, 15.0, 15.0, 0.0, 45.0, 45.0, // 7
        15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0,  15.0, 15.0, 0.0, 45.0, 45.0, // 8
        15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0,  15.0, 0.0, 45.0, 45.0, // 9
        15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 15.0, 0.0,  0.0, 45.0, 45.0, // 10
        0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0, 0.0,  0.0,  // 11
        45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 0.0, 0.0,  75.0, // 12
        45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 0.0, 75.0, 0.0}; // 13

    for (auto& e : tempEqVect)
        e /= 100;
    QuantLib::Matrix tempEqMatrix = QuantLib::Matrix(13, 13, tempEqVect.begin(), tempEqVect.end());
    for (QuantLib::Size i = 0; i < 13; i++)
        for (QuantLib::Size j = 0; j < 13; j++)
            crossBucketCorrelationsEquity_[FrtbParameters::EquityBucketLabels[i]]
                                          [FrtbParameters::EquityBucketLabels[j]] = tempEqMatrix[i][j];

    // Credit - Across Bucket Correlations
    // Values are pre-scaled by rating adjustment (gamma_rating)
    // BCBS: buckets 1-8 = IG, 9-15 = HY (0.5x multiplier for IG vs HY crossings)
    // CRR2: buckets 1-10 = IG, 11-18 = HY (0.5x multiplier for IG vs HY crossings)

    vector<string> CreditBucketLabels;
    vector<QuantLib::Real> tempCredSectVect;
    QuantLib::Size matrixSize;

    if (regulationParameters_ == FrtbParameters::RegulationParameters::BCBS) {
        // BCBS 18x18 matrix with pre-scaled correlations
        CreditBucketLabels = {"1",  "2",  "3",  "4",  "5",  "6",  "7",  "8",  "9",
                              "10", "11", "12", "13", "14", "15", "16", "17", "18"};
        matrixSize = 18;
        tempCredSectVect = {
            // MAR 21.57 (2) - BCBS framework
            // MAR 21.61 - same for CSR CTP
            // Correlations between buckets 1-8 (IG) and 9-15 (HY) are scaled by 0.5
            //  1      2      3      4      5      6      7      8      9      10     11
            //  12     13     14     15     16     17     18
            0.0,   75.0,  10.0,  20.0,  25.0,  20.0,  15.0,  10.0,  50.0,  37.5,  5.0,
            10.0,  12.5,  10.0,  7.5,   0.0,   45.0,  45.0, // 1
            75.0,  0.0,   5.0,   15.0,  20.0,  15.0,  10.0,  10.0,  37.5,  50.0,  2.5,
            7.5,   10.0,  7.5,   5.0,   0.0,   45.0,  45.0, // 2
            10.0,  5.0,   0.0,   5.0,   15.0,  20.0,  5.0,   20.0,  5.0,   2.5,   50.0,
            2.5,   7.5,   10.0,  2.5,   0.0,   45.0,  45.0, // 3
            20.0,  15.0,  5.0,   0.0,   20.0,  25.0,  5.0,   5.0,   10.0,  7.5,   2.5,
            50.0,  10.0,  12.5,  2.5,   0.0,   45.0,  45.0, // 4
            25.0,  20.0,  15.0,  20.0,  0.0,   25.0,  5.0,   15.0,  12.5,  10.0,  7.5,
            10.0,  50.0,  12.5,  2.5,   0.0,   45.0,  45.0, // 5
            20.0,  15.0,  20.0,  25.0,  25.0,  0.0,   5.0,   20.0,  10.0,  7.5,   10.0,
            12.5,  12.5,  50.0,  2.5,   0.0,   45.0,  45.0, // 6
            15.0,  10.0,  5.0,   5.0,   5.0,   5.0,   0.0,   5.0,   7.5,   5.0,   2.5,
            2.5,   2.5,   2.5,   50.0,  0.0,   45.0,  45.0, // 7
            10.0,  10.0,  20.0,  5.0,   15.0,  20.0,  5.0,   0.0,   5.0,   5.0,   10.0,
            2.5,   7.5,   10.0,  2.5,   0.0,   45.0,  45.0, // 8
            50.0,  37.5,  5.0,   10.0,  12.5,  10.0,  7.5,   5.0,   0.0,   75.0,  10.0,
            20.0,  25.0,  20.0,  15.0,  0.0,   45.0,  45.0, // 9
            37.5,  50.0,  2.5,   7.5,   10.0,  7.5,   5.0,   5.0,   75.0,  0.0,   5.0,
            15.0,  20.0,  15.0,  10.0,  0.0,   45.0,  45.0, // 10
            5.0,   2.5,   50.0,  2.5,   7.5,   10.0,  2.5,   10.0,  10.0,  5.0,   0.0,
            5.0,   15.0,  20.0,  5.0,   0.0,   45.0,  45.0, // 11
            10.0,  7.5,   2.5,   50.0,  10.0,  12.5,  2.5,   2.5,   20.0,  15.0,  5.0,
            0.0,   20.0,  25.0,  5.0,   0.0,   45.0,  45.0, // 12
            12.5,  10.0,  7.5,   10.0,  50.0,  12.5,  2.5,   7.5,   25.0,  20.0,  15.0,
            20.0,  0.0,   25.0,  5.0,   0.0,   45.0,  45.0, // 13
            10.0,  7.5,   10.0,  12.5,  12.5,  50.0,  2.5,   10.0,  20.0,  15.0,  20.0,
            25.0,  25.0,  0.0,   5.0,   0.0,   45.0,  45.0, // 14
            7.5,   5.0,   2.5,   2.5,   2.5,   2.5,   50.0,  2.5,   15.0,  10.0,  5.0,
            5.0,   5.0,   5.0,   0.0,   0.0,   45.0,  45.0, // 15
            0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0,
            0.0,   0.0,   0.0,   0.0,   0.0,   0.0,   0.0, // 16
            45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,
            45.0,  45.0,  45.0,  45.0,  0.0,   0.0,   75.0, // 17
            45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,  45.0,
            45.0,  45.0,  45.0,  45.0,  0.0,   75.0,  0.0}; // 18

    } else if (regulationParameters_ == FrtbParameters::RegulationParameters::CRR2) {
        // CRR2 Article 325al Table 5
        // Correlations between buckets 1-10 (IG) and 11-18 (HY) are scaled by 0.5
        CreditBucketLabels = {"1",  "2",  "3",  "4",  "5",  "6",  "7",  "8",  "9",  "10",
                              "11", "12", "13", "14", "15", "16", "17", "18", "19", "20"};
        matrixSize = 20;
        tempCredSectVect = {
            // Row 1: Bucket 1 (IG, group [1,2,11])
            0.0,  100.0, 75.0, 10.0, 20.0, 25.0, 20.0, 15.0, 10.0, 10.0,
            50.0, 37.5,  5.0,  10.0, 12.5, 10.0, 7.5,  0.0,  45.0, 45.0,
            // Row 2: Bucket 2 (IG, group [1,2,11])
            100.0, 0.0,  75.0, 10.0, 20.0, 25.0, 20.0, 15.0, 10.0, 10.0,
            50.0,  37.5, 5.0,  10.0, 12.5, 10.0, 7.5,  0.0,  45.0, 45.0,
            // Row 3: Bucket 3 (IG, group [3,12])
            75.0, 75.0, 0.0,  5.0,  15.0, 20.0, 15.0, 10.0, 10.0, 10.0,
            37.5, 50.0, 2.5,  7.5,  10.0, 7.5,  5.0,  0.0,  45.0, 45.0,
            // Row 4: Bucket 4 (IG, group [4,13])
            10.0, 10.0, 5.0,  0.0,  5.0,  15.0, 20.0, 5.0,  20.0, 20.0,
            5.0,  2.5,  50.0, 2.5,  7.5,  10.0, 2.5,  0.0,  45.0, 45.0,
            // Row 5: Bucket 5 (IG, group [5,14])
            20.0, 20.0, 15.0, 5.0,  0.0,  20.0, 25.0, 5.0,  5.0,  5.0,
            10.0, 7.5,  2.5,  50.0, 10.0, 12.5, 2.5,  0.0,  45.0, 45.0,
            // Row 6: Bucket 6 (IG, group [6,15])
            25.0, 25.0, 20.0, 15.0, 20.0, 0.0,  25.0, 5.0,  15.0, 15.0,
            12.5, 10.0, 7.5,  10.0, 50.0, 12.5, 2.5,  0.0,  45.0, 45.0,
            // Row 7: Bucket 7 (IG, group [7,16])
            20.0, 20.0, 15.0, 20.0, 25.0, 25.0, 0.0,  5.0,  20.0, 20.0,
            10.0, 7.5,  10.0, 12.5, 12.5, 50.0, 2.5,  0.0,  45.0, 45.0,
            // Row 8: Bucket 8 (IG, group [8,17])
            15.0, 15.0, 10.0, 5.0,  5.0,  5.0,  5.0,  0.0,  5.0,  5.0,
            7.5,  5.0,  2.5,  2.5,  2.5,  2.5,  50.0, 0.0,  45.0, 45.0,
            // Row 9: Bucket 9 (IG, group [9,10])
            10.0, 10.0, 10.0, 20.0, 5.0,  15.0, 20.0, 5.0,  0.0,  100.0,
            5.0,  5.0,  10.0, 2.5,  7.5,  10.0, 2.5,  0.0,  45.0, 45.0,
            // Row 10: Bucket 10 (IG, group [9,10])
            10.0, 10.0, 10.0, 20.0, 5.0,  15.0, 20.0, 5.0,  100.0, 0.0,
            5.0,  5.0,  10.0, 2.5,  7.5,  10.0, 2.5,  0.0,  45.0, 45.0,
            // Row 11: Bucket 11 (HY, group [1,2,11])
            50.0, 50.0, 37.5, 5.0,  10.0, 12.5, 10.0, 7.5,  5.0,  5.0,
            0.0,  75.0, 10.0, 20.0, 25.0, 20.0, 15.0, 0.0,  45.0, 45.0,
            // Row 12: Bucket 12 (HY, group [3,12])
            37.5, 37.5, 50.0, 2.5,  7.5,  10.0, 7.5,  5.0,  5.0,  5.0,
            75.0, 0.0,  5.0,  15.0, 20.0, 15.0, 10.0, 0.0,  45.0, 45.0,
            // Row 13: Bucket 13 (HY, group [4,13])
            5.0,  5.0,  2.5,  50.0, 2.5,  7.5,  10.0, 2.5,  10.0, 10.0,
            10.0, 5.0,  0.0,  5.0,  15.0, 20.0, 5.0,  0.0,  45.0, 45.0,
            // Row 14: Bucket 14 (HY, group [5,14])
            10.0, 10.0, 7.5,  2.5,  50.0, 10.0, 12.5, 2.5,  2.5,  2.5,
            20.0, 15.0, 5.0,  0.0,  20.0, 25.0, 5.0,  0.0,  45.0, 45.0,
            // Row 15: Bucket 15 (HY, group [6,15])
            12.5, 12.5, 10.0, 7.5,  10.0, 50.0, 12.5, 2.5,  7.5,  7.5,
            25.0, 20.0, 15.0, 20.0, 0.0,  25.0, 5.0,  0.0,  45.0, 45.0,
            // Row 16: Bucket 16 (HY, group [7,16])
            10.0, 10.0, 7.5,  10.0, 12.5, 12.5, 50.0, 2.5,  10.0, 10.0,
            20.0, 15.0, 20.0, 25.0, 25.0, 0.0,  5.0,  0.0,  45.0, 45.0,
            // Row 17: Bucket 17 (HY, group [8,17])
            7.5,  7.5,  5.0,  2.5,  2.5,  2.5,  2.5,  50.0, 2.5,  2.5,
            15.0, 10.0, 5.0,  5.0,  5.0,  5.0,  0.0,  0.0,  45.0, 45.0,
            // Row 18: Bucket 18 (HY, group [18])
            0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,
            0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,  0.0,
            // Row 19: Bucket 19 (Index, group [19])
            45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0,
            45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 0.0,  0.0,  75.0,
            // Row 20: Bucket 20 (Residual, group [20])
            45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0,
            45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 45.0, 0.0,  75.0, 0.0};
    }

    // Common processing for both BCBS and CRR2
    for (auto& e : tempCredSectVect)
        e /= 100.;
    QuantLib::Matrix tempCredSectMatrix = QuantLib::Matrix(matrixSize, matrixSize, tempCredSectVect.begin(), tempCredSectVect.end());
    for (QuantLib::Size i = 0; i < matrixSize; i++)
        for (QuantLib::Size j = 0; j < matrixSize; j++)
            crossBucketCorrelationsCSRNonSec_[CreditBucketLabels[i]][CreditBucketLabels[j]] = tempCredSectMatrix[i][j];
}

double FrtbCorrelationParameters::girrDeltaIntraBucketCorrelation(const CrifRecord& record1,
                                                                  const CrifRecord& record2) const {
    return girrDeltaIntraBucketCorrelation(record1.label1, record2.label1, record1.label2, record2.label2);
}

double FrtbCorrelationParameters::girrDeltaIntraBucketCorrelation(const std::string& tenor1, const std::string& tenor2,
                                                                  const std::string& curve1,
                                                                  const std::string& curve2) const {
    if (tenor1 == "XCCY" || tenor2 == "XCCY") {
        return 0;
    } else if (tenor1 == "INFL" && tenor2 == "INFL") {
        return 0.999;
    } else if ((tenor1 == "INFL" && tenor2 != "INFL") || (tenor2 == "INFL" && tenor1 != "INFL")) {
        return 0.4;
    }
    QL_REQUIRE(
        (intraBucketCorrelationsGIRR_.count(tenor1) > 0 && intraBucketCorrelationsGIRR_.at(tenor1).count(tenor2) > 0),
        "No FRTB: GIRR IntraBucketCorrelations defined for " << tenor1 << ", " << tenor2);
    double rho = intraBucketCorrelationsGIRR_.at(tenor1).at(tenor2);
    if (curve1 != curve2) {
        rho = rho * 0.999;
    }
    return rho;
}

double FrtbCorrelationParameters::commodityDeltaIntraBucketCorrelation(const std::string& bucket,
                                                                       const CrifRecord& record1,
                                                                       const CrifRecord& record2) const {
    return commodityDeltaIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, record1.label1,
                                                record2.label1, record1.label2, record2.label2);
}

double FrtbCorrelationParameters::commodityDeltaIntraBucketCorrelation(
    const std::string& bucket, const std::string& underlying1, const std::string& underlying2,
    const std::string& tenor1, const std::string& tenor2, const std::string& deliveryLocation1,
    const std::string& deliveryLocation2) const {
    double rhoCty = 1.;
    double rhoTenor = 1.;
    double rhoBasis = 1.;
    // MAR 21.83 (1)
    if (underlying1 != underlying2) {
        QL_REQUIRE(intraBucketCorrelationsCommodity_.count(bucket) > 0,
                   "No FRTB: Commodity IntraBucketCorrelations defined for bucket: " << bucket);
        rhoCty = intraBucketCorrelationsCommodity_.at(bucket);
    }
    // MAR 21.83 (2)
    rhoTenor = 1.;
    if (tenor1 != tenor2) {
        rhoTenor = 0.99;
    }
    // MAR 21.83 (3)
    rhoBasis = 1.;
    if (deliveryLocation1 != deliveryLocation2) {
        rhoBasis = 0.999;
    }
    return rhoCty * rhoTenor * rhoBasis;
}

double FrtbCorrelationParameters::equityDeltaIntraBucketCorrelation(const std::string& bucket,
                                                                    const CrifRecord& record1,
                                                                    const CrifRecord& record2) const {
    return equityDeltaIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, record1.label2,
                                             record2.label2);
}

double FrtbCorrelationParameters::equityDeltaIntraBucketCorrelation(const std::string& bucket,
                                                                    const std::string& underlying1,
                                                                    const std::string& underlying2,
                                                                    const std::string& spotRepo1,
                                                                    const std::string& spotRepo2) const {
    double rhoUnderlying = 1;
    double rhoSpotRepo = 1;
    if (underlying1 != underlying2) {
        auto corrIt = intraBucketCorrelationsEquity_.find(bucket);
        QL_REQUIRE(corrIt != intraBucketCorrelationsEquity_.end(),
                   "No equity intrabucket correlation for bucket " << bucket);
        rhoUnderlying = corrIt->second;
    }
    if (spotRepo1 != spotRepo2) {
        rhoSpotRepo = 0.999;
    }
    return rhoUnderlying * rhoSpotRepo;
}

double creditRhoUnderlying(const std::string& bucket, const std::string& underlying1, const std::string& underlying2) {
    double rhoUnderlying = 1.0;
    if (bucket == "16") {
        // MAR 21.56 bucket 16
        rhoUnderlying = 0.0;
    } else if (bucket == "17" || bucket == "18") {
        // MAR 21.55: buckets 17-18
        rhoUnderlying = underlying1 == underlying2 ? 1.0 : 0.80;
    } else {
        // MAR 21.54: buckets 1-15
        rhoUnderlying = underlying1 == underlying2 ? 1.0 : 0.35;
    }
    return rhoUnderlying;
}

double creditRhoTenor(const std::string& bucket, const std::string& tenor1, const std::string& tenor2) {
    return tenor1 == tenor2 ? 1.0 : 0.65;
}

double FrtbCorrelationParameters::creditNonSecuritizationIntraBucketCorrelation(const std::string& bucket,
                                                                                const CrifRecord& record1,
                                                                                const CrifRecord& record2) const {
    return creditNonSecuritizationIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, record1.label1,
                                                         record2.label1, record1.label2, record2.label2);
}

double FrtbCorrelationParameters::creditNonSecuritizationIntraBucketCorrelation(
    const std::string& bucket, const std::string& underlying1, const std::string& underlying2,
    const std::string& tenor1, const std::string& tenor2, const std::string& spreadType1,
    const std::string& spreadType2) const {
    double rhoUnderlying = creditRhoUnderlying(bucket, underlying1, underlying2);
    double rhoTenor = creditRhoTenor(bucket, tenor1, tenor2);
    double rhoBasis = spreadType1 == spreadType2 ? 1.0 : 0.999;
    return rhoUnderlying * rhoTenor * rhoBasis;
}

double FrtbCorrelationParameters::creditCorrelationTradingPortfolioIntraBucketCorrelation(
    const std::string& bucket, const CrifRecord& record1, const CrifRecord& record2) const {
    return creditCorrelationTradingPortfolioIntraBucketCorrelation(
        bucket, record1.qualifier, record2.qualifier, record1.label1, record2.label1, record1.label2, record2.label2);
}

double FrtbCorrelationParameters::creditCorrelationTradingPortfolioIntraBucketCorrelation(
    const std::string& bucket, const std::string& underlying1, const std::string& underlying2,
    const std::string& tenor1, const std::string& tenor2, const std::string& spreadType1,
    const std::string& spreadType2) const {
    double rhoUnderlying = creditRhoUnderlying(bucket, underlying1, underlying2);
    double rhoTenor = creditRhoTenor(bucket, tenor1, tenor2);
    double rhoBasis = spreadType1 == spreadType2 ? 1.0 : 0.99;
    return rhoUnderlying * rhoTenor * rhoBasis;
}

double FrtbCorrelationParameters::creditSecuritizationExCTPIntraBucketCorrelation(const std::string& bucket,
                                                                                  const CrifRecord& record1,
                                                                                  const CrifRecord& record2) const {
    return creditSecuritizationExCTPIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, record1.label1,
                                                           record2.label1, record1.label2, record2.label2);
}

double FrtbCorrelationParameters::creditSecuritizationExCTPIntraBucketCorrelation(
    const std::string& bucket, const std::string& underlying1, const std::string& underlying2,
    const std::string& tenor1, const std::string& tenor2, const std::string& spreadType1,
    const std::string& spreadType2) const {
    double rhoUnderlying = 1.0;
    double rhoTenor = 1.0;
    double rhoBasis = 1.0;
    if (bucket == "25") {
        // Mar 21.69
        return 0.0;
    }
    rhoUnderlying = underlying1 == underlying2 ? 1.0 : 0.40;
    rhoTenor = tenor1 == tenor2 ? 1.0 : 0.80;
    rhoBasis = spreadType1 == spreadType2 ? 1.0 : 0.999;
    return rhoUnderlying * rhoTenor * rhoBasis;
}

double FrtbCorrelationParameters::computeRhoOptionMaturity(const CrifRecord& record1,
                                                           const CrifRecord& record2) const {
    constexpr double alpha = 0.01;
    double rhoOptionMaturity = 1.0;
    double tenor1 = parseReal(record1.label1);
    double tenor2 = parseReal(record2.label1);

    QuantLib::Real Tk, Tl;
    Tk = std::min(10.0, tenor1);
    Tl = std::min(10.0, tenor2);
    rhoOptionMaturity = std::exp(-alpha * std::fabs(Tk - Tl) / std::min(Tk, Tl));
    return rhoOptionMaturity;
}

double FrtbCorrelationParameters::computeRhoUnderlyingExpiry(const CrifRecord& record1,
                                                             const CrifRecord& record2) const {
    constexpr double alpha = 0.01;
    double rhoOptionUnderlying = 1.0;
    if (record1.label2 == "XCCY" || record2.label2 == "XCCY") {
        rhoOptionUnderlying = 0.0;
    } else if (record1.label2 == "INFL" || record2.label2 == "INFL") {
        rhoOptionUnderlying = 0.4;
    } else {
        auto TkUnd = std::min(10.0, parseReal(record1.label2));
        auto TlUnd = std::min(10.0, parseReal(record2.label2));
        rhoOptionUnderlying = std::exp(-alpha * std::fabs(TkUnd - TlUnd) / std::min(TkUnd, TlUnd));
    }
    return rhoOptionUnderlying;
}

double FrtbCorrelationParameters::computeRhoDeltaForVegaCorrelation(FrtbParameters::RiskClass riskClass,
                                                                    const std::string& bucket,
                                                                    const CrifRecord& record1,
                                                                    const CrifRecord& record2) const {

    double rhoDelta = 1.0;
    switch (riskClass) {
    case FrtbParameters::RiskClass::Commodity:
        rhoDelta = commodityDeltaIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "", "", "");
        break;
    case FrtbParameters::RiskClass::CSRNonSec:
        rhoDelta =
            creditNonSecuritizationIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "", "", "");
        break;
    case FrtbParameters::RiskClass::CSRCorrCTP:
        rhoDelta = creditCorrelationTradingPortfolioIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier,
                                                                           "", "", "", "");
        break;
    case FrtbParameters::RiskClass::CSRNonCorrNonCRT:
        rhoDelta = creditSecuritizationExCTPIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "",
                                                                   "", "");
        break;
    default:

        rhoDelta = intraBucketCorrelation(FrtbParameters::CapitalRequirement::Delta, riskClass, bucket, record1,
                                          record2, FrtbParameters::CorrelationScenario::Medium);
        break;
    }
    return rhoDelta;
}

// CRR2 Article 325av: ERM II Adjunct Currencies
// These currencies maintain stable exchange rates with EUR through ERM II
static const std::set<std::string> adjunctCurrencies = {"DKK", "BGN", "NRL"};

bool FrtbCorrelationParameters::isAdjunctEurPair(const std::string& currency1,
                                                  const std::string& currency2) const {
    // Check if one currency is EUR and the other is an ERM II adjunct currency
    // Order-independent: EUR-DKK and DKK-EUR both return true
    return (currency1 == "EUR" && adjunctCurrencies.count(currency2) > 0) ||
           (currency2 == "EUR" && adjunctCurrencies.count(currency1) > 0);
}

double FrtbCorrelationParameters::intraBucketCorrelation(FrtbParameters::CapitalRequirement capReq,
                                                         FrtbParameters::RiskClass riskClass, const std::string& bucket,
                                                         const CrifRecord& record1, const CrifRecord& record2,
                                                         FrtbParameters::CorrelationScenario scenario) const {
    if (record1 == record2) {
        return 1.0;
    }
    QuantLib::Real rho = 0;
    if (capReq == FrtbParameters::CapitalRequirement::Delta) {
        if (riskClass == FrtbParameters::RiskClass::GIRR) {
            rho = girrDeltaIntraBucketCorrelation(record1, record2);
        } else if (riskClass == FrtbParameters::RiskClass::Commodity) {
            rho = commodityDeltaIntraBucketCorrelation(bucket, record1, record2);
        } else if (riskClass == FrtbParameters::RiskClass::FX) {
            // this is only needed to prevent the Vega risk calculation from crashing
            return 1.;
        } else if (riskClass == FrtbParameters::RiskClass::Equity) {
            rho = equityDeltaIntraBucketCorrelation(bucket, record1, record2);
        } else if (riskClass == FrtbParameters::RiskClass::CSRNonSec) {
            rho = creditNonSecuritizationIntraBucketCorrelation(bucket, record1, record2);
        } else if (riskClass == FrtbParameters::RiskClass::CSRCorrCTP) {
            rho = creditCorrelationTradingPortfolioIntraBucketCorrelation(bucket, record1, record2);
        } else if (riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT) { // MAR 21.68
            rho = creditSecuritizationExCTPIntraBucketCorrelation(bucket, record1, record2);
        } else {
            QL_FAIL("FRTB: Delta Intra-Bucket correlations not yet supported for risk class: " << to_string(riskClass));
        }

    } else if (capReq == FrtbParameters::CapitalRequirement::Vega) { // MAR 21.93 (1)
        double rhoDelta = computeRhoDeltaForVegaCorrelation(riskClass, bucket, record1, record2);
        double rhoOptionMaturity = computeRhoOptionMaturity(record1, record2);
        if (riskClass == FrtbParameters::RiskClass::GIRR) { // MAR 21.93
            double rhoOptionUnderlying = computeRhoUnderlyingExpiry(record1, record2);
            // ToDo MAR 21.93 (2)
            rho = std::min(rhoOptionMaturity * rhoOptionUnderlying, 1.);
        } else { // MAR 21.94
            rho = std::min(rhoDelta * rhoOptionMaturity, 1.);
        }
    } else if (capReq == FrtbParameters::CapitalRequirement::Curvature) {
        switch (riskClass) {
        case FrtbParameters::RiskClass::Equity:
            rho = equityDeltaIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "");
            break;
        case FrtbParameters::RiskClass::Commodity:
            rho = commodityDeltaIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "", "", "");
            break;
        case FrtbParameters::RiskClass::CSRNonSec:
            rho = creditNonSecuritizationIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "",
                                                                "", "");
            break;
        case FrtbParameters::RiskClass::CSRCorrCTP:
            rho = creditCorrelationTradingPortfolioIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier,
                                                                          "", "", "", "");
            break;
        case FrtbParameters::RiskClass::CSRNonCorrNonCRT:
            rho = creditSecuritizationExCTPIntraBucketCorrelation(bucket, record1.qualifier, record2.qualifier, "", "",
                                                                  "", "");
            break;
        default:
            QL_FAIL("There should be no correlation parameter for curvature risk for " << riskClass << " needed.");
        }
        rho = std::pow(rho, 2.0);
    }
    return applyScenarioToCorrelation(rho, scenario);
}

QuantLib::Real FrtbCorrelationParameters::crossBucketCorrelation(FrtbParameters::CapitalRequirement capReq,
                                                                 FrtbParameters::RiskClass riskClass,
                                                                 const string& bucket1, const string& bucket2,
                                                                 FrtbParameters::CorrelationScenario scenario) const {
    // MAR 21.95 states that this holds for Delta as well as for Vega
    QL_REQUIRE(riskClass == FrtbParameters::RiskClass::GIRR || riskClass == FrtbParameters::RiskClass::Commodity ||
                   riskClass == FrtbParameters::RiskClass::FX || riskClass == FrtbParameters::RiskClass::Equity ||
                   riskClass == FrtbParameters::RiskClass::CSRNonSec ||
                   riskClass == FrtbParameters::RiskClass::CSRCorrCTP ||
                   riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT,
               "FRTB: Across-Bucket correlations not yet supported for risk class: " << to_string(riskClass));

    QuantLib::Real gamma;

    // CRR2 Article 325ag(2): Special correlation for EUR + adjunct currency pairs
    // Article 325ag(2): γbc = 80% for interest rate risk factors between EUR and
    // currencies referred to in Article 325av (DKK, BGN, NRL - ERM II adjunct currencies)
    if (riskClass == FrtbParameters::RiskClass::GIRR &&
        regulationParameters_ == FrtbParameters::RegulationParameters::CRR2 &&
        isAdjunctEurPair(bucket1, bucket2)) {
        gamma = 0.8;  // Article 325ag(2): 80% correlation
    } else if ((riskClass == FrtbParameters::RiskClass::Commodity) && ((bucket1 == "11") || (bucket2 == "11"))) {
        gamma = 0.; // MAR 21.85
    } else if (riskClass == FrtbParameters::RiskClass::Equity) {
        QL_REQUIRE(((crossBucketCorrelationsEquity_.count(bucket1) > 0) &&
                    (crossBucketCorrelationsEquity_.at(bucket1).count(bucket2) > 0)),
                   "No FRTB: Equity crossBucketCorrelationsEquity_ defined for buckets: " << bucket1 << ", "
                                                                                          << bucket2);
        gamma = crossBucketCorrelationsEquity_.at(bucket1).at(bucket2); // MAR 21.80
    } else if (riskClass == FrtbParameters::RiskClass::CSRNonSec ||
               riskClass == FrtbParameters::RiskClass::CSRCorrCTP) { // MAR 21.57 & MAR 21.61
        // Correlation matrices are pre-scaled by rating adjustment factor (gamma_rating)
        // No need to multiply by gamma_rating at runtime
        QL_REQUIRE(((crossBucketCorrelationsCSRNonSec_.count(bucket1) > 0) &&
                    (crossBucketCorrelationsCSRNonSec_.at(bucket1).count(bucket2) > 0)),
                   "No FRTB: Credit crossBucketCorrelationsCSRNonSec_ defined for buckets: " << bucket1 << ", "
                                                                                             << bucket2);
        gamma = crossBucketCorrelationsCSRNonSec_.at(bucket1).at(bucket2);
    } else if (riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT) {
        gamma = 0.; // MAR 21.70
    } else {
        QL_REQUIRE((crossBucketCorrelations_.count(riskClass) > 0),
                   "No FRTB: crossBucketCorrelations defined for riskClass: " << to_string(riskClass));
        gamma = crossBucketCorrelations_.at(riskClass);
    }
    if (capReq == FrtbParameters::CapitalRequirement::Curvature) {
        gamma = std::pow(gamma, 2.0);
    }
    return applyScenarioToCorrelation(gamma, scenario);
}

double
FrtbCorrelationParameters::applyScenarioToCorrelation(double rho,
                                                      FrtbParameters::CorrelationScenario scenario) const { // MAR 21.6
    if (scenario == FrtbParameters::CorrelationScenario::Medium)
        return rho;
    else if (scenario == FrtbParameters::CorrelationScenario::Low)
        return std::max(2 * rho - 1., 0.75 * rho);
    else if (scenario == FrtbParameters::CorrelationScenario::High)
        return std::min(rho * 1.25, 1.);
    QL_FAIL("Frtb: Correlation Scenario not recognized.");
}

ore::analytics::FrtbParameters::CorrelationScenario parseFrtbCorrelationScenario(const std::string& s) {
    static map<string, ore::analytics::FrtbParameters::CorrelationScenario> m = {
        {"Empty", ore::analytics::FrtbParameters::CorrelationScenario::Empty},
        {"High", ore::analytics::FrtbParameters::CorrelationScenario::High},
        {"Low", ore::analytics::FrtbParameters::CorrelationScenario::Low},
        {"Medium", ore::analytics::FrtbParameters::CorrelationScenario::Medium},
        {"Total", ore::analytics::FrtbParameters::CorrelationScenario::TOTAL},
        {"Maximum", ore::analytics::FrtbParameters::CorrelationScenario::TOTAL}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("FrtbCorrelationScenario \"" << s << "\" not recognized");
    }
}

ore::analytics::FrtbParameters::RiskClass parseFrtbRiskClass(const std::string& str) {
    QL_REQUIRE(riskClassMap.right.count(str) == 1, "No mapping found for " << str);
    return riskClassMap.right.at(str);
}

ore::analytics::FrtbParameters::CapitalRequirement parseFrtbCapitalRequirement(const std::string& str) {
    QL_REQUIRE(capitalRequirementMap.right.count(str) == 1, "No mapping found for " << str);
    return capitalRequirementMap.right.at(str);
}

FrtbParameters::CapitalRequirement parseFrtbCapitalRequirements(const std::string& str) {
    QL_REQUIRE(capitalRequirementMap.right.count(str) == 1, "No mapping found for " << str);
    return capitalRequirementMap.right.at(str);
}

} // namespace analytics
} // namespace ore

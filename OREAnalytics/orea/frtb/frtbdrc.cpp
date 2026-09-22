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

/*! \file orea/frtb/frtbdrc.cpp
    \brief FRTB DRC (Default Risk Charge) calculation
    \ingroup frtb
*/

#include <orea/frtb/frtbdrc.hpp>
#include <orea/frtb/frtbcalculator.hpp>
#include <orea/frtb/frtbriskweights.hpp>
#include <orea/frtb/frtbparameters.hpp>
#include <ored/utilities/log.hpp>
#include <algorithm>
#include <cmath>

namespace ore {
namespace analytics {

std::string toString(DrcNonSecBucket bucket) {
    switch (bucket) {
        case DrcNonSecBucket::Corporates: return "CORPORATES";
        case DrcNonSecBucket::Sovereigns: return "SOVEREIGNS";
        case DrcNonSecBucket::LocalGovernments: return "LOCAL GOVERNMENTS";
        default:
            QL_FAIL("Unknown DrcNonSecBucket enum value");
    }
}

DrcNonSecBucket parseDrcNonSecBucket(const std::string& str) {
    if (str == "CORPORATES") return DrcNonSecBucket::Corporates;
    if (str == "SOVEREIGNS") return DrcNonSecBucket::Sovereigns;
    if (str == "LOCAL GOVERNMENTS") return DrcNonSecBucket::LocalGovernments;
    QL_FAIL("Unknown DRC Non-Sec bucket: " + str);
}

std::string toString(CreditQuality quality) {
    switch (quality) {
        case CreditQuality::AAA: return "AAA";
        case CreditQuality::AA_Plus: return "AA+";
        case CreditQuality::AA: return "AA";
        case CreditQuality::AA_Minus: return "AA-";
        case CreditQuality::A_Plus: return "A+";
        case CreditQuality::A: return "A";
        case CreditQuality::A_Minus: return "A-";
        case CreditQuality::BBB_Plus: return "BBB+";
        case CreditQuality::BBB: return "BBB";
        case CreditQuality::BBB_Minus: return "BBB-";
        case CreditQuality::BB_Plus: return "BB+";
        case CreditQuality::BB: return "BB";
        case CreditQuality::BB_Minus: return "BB-";
        case CreditQuality::B_Plus: return "B+";
        case CreditQuality::B: return "B";
        case CreditQuality::B_Minus: return "B-";
        case CreditQuality::CCC_Plus: return "CCC+";
        case CreditQuality::CCC: return "CCC";
        case CreditQuality::CCC_Minus: return "CCC-";
        case CreditQuality::CC: return "CC";
        case CreditQuality::C: return "C";
        case CreditQuality::D: return "D";
        case CreditQuality::Unrated: return "UNRATED";
        case CreditQuality::Defaulted: return "DEFAULTED";
        case CreditQuality::ZeroRw: return "ZERO_RW";
        default:
            QL_FAIL("Unknown CreditQuality enum value");
    }
}

CreditQuality parseCreditQuality(const std::string& str) {
    if (str == "AAA") return CreditQuality::AAA;
    if (str == "AA+") return CreditQuality::AA_Plus;
    if (str == "AA") return CreditQuality::AA;
    if (str == "AA-") return CreditQuality::AA_Minus;
    if (str == "A+") return CreditQuality::A_Plus;
    if (str == "A") return CreditQuality::A;
    if (str == "A-") return CreditQuality::A_Minus;
    if (str == "BBB+") return CreditQuality::BBB_Plus;
    if (str == "BBB") return CreditQuality::BBB;
    if (str == "BBB-") return CreditQuality::BBB_Minus;
    if (str == "BB+") return CreditQuality::BB_Plus;
    if (str == "BB") return CreditQuality::BB;
    if (str == "BB-") return CreditQuality::BB_Minus;
    if (str == "B+") return CreditQuality::B_Plus;
    if (str == "B") return CreditQuality::B;
    if (str == "B-") return CreditQuality::B_Minus;
    if (str == "CCC+") return CreditQuality::CCC_Plus;
    if (str == "CCC") return CreditQuality::CCC;
    if (str == "CCC-") return CreditQuality::CCC_Minus;
    if (str == "CC") return CreditQuality::CC;
    if (str == "C") return CreditQuality::C;
    if (str == "D") return CreditQuality::D;
    if (str == "UNRATED") return CreditQuality::Unrated;
    if (str == "DEFAULTED") return CreditQuality::Defaulted;
    if (str == "ZERO_RW") return CreditQuality::ZeroRw;
    QL_FAIL("Unknown credit quality: " + str);
}

std::string toString(Seniority seniority) {
    switch (seniority) {
        case Seniority::Covered: return "COVERED";
        case Seniority::Senior: return "SENIOR";
        case Seniority::NonSenior: return "NON-SENIOR";
        case Seniority::Equity: return "EQUITY";
        default:
            QL_FAIL("Unknown Seniority enum value");
    }
}

Seniority parseSeniority(const std::string& str) {
    if (str == "COVERED") return Seniority::Covered;
    if (str == "SENIOR") return Seniority::Senior;
    if (str == "NON-SENIOR" || str == "NON SENIOR") return Seniority::NonSenior;
    if (str == "EQUITY") return Seniority::Equity;
    QL_FAIL("Unknown seniority: " + str);
}

std::vector<Seniority> getSeniorityHierarchy(QuantLib::Size drcNsVariant) {
    // MAR 22.16, 22.19(1) - Seniority waterfall hierarchy
    if (drcNsVariant == 2) {
        return {Seniority::Covered, Seniority::Senior, Seniority::NonSenior, Seniority::Equity};
    } else {
        return {Seniority::Senior, Seniority::NonSenior, Seniority::Equity};
    }
}

const std::string& drcCtpBankingBookRw(const drcBucketKey& k) { return k.trancheThickness; }
const std::string& drcCtpLabel2(const drcBucketKey& k) { return k.seniority; }

double calculateHbr(double longTotal, double shortTotal) {
    const double denominator = longTotal + std::abs(shortTotal);
    return (denominator != 0.0) ? longTotal / denominator : 0.0;
}

double applyHbr(double longRw, double shortRw, double hbr) {
    return longRw + hbr * shortRw;
}

namespace {

static const std::vector<DrcNonSecBucket> DRC_NON_SEC_BUCKETS = {
    DrcNonSecBucket::Corporates,
    DrcNonSecBucket::Sovereigns,
    DrcNonSecBucket::LocalGovernments
};

// MAR 22.12 - Risk weights for credit qualities
double getCreditQualityRiskWeight(CreditQuality quality) {
    switch (quality) {
        case CreditQuality::AAA: return 0.005;
        case CreditQuality::AA: return 0.02;
        case CreditQuality::A: return 0.03;
        case CreditQuality::BBB: return 0.06;
        case CreditQuality::BB: return 0.15;
        case CreditQuality::B: return 0.30;
        case CreditQuality::CCC:
        case CreditQuality::CC:
        case CreditQuality::C: return 0.50;
        case CreditQuality::Unrated: return 0.15;
        case CreditQuality::Defaulted: return 1.00;
        case CreditQuality::ZeroRw: return 0.00;
        default:
            QL_FAIL("No DRC risk weight for credit quality: " + toString(quality));
    }
}

// String overload for convenience
double getCreditQualityRiskWeight(const std::string& quality) {
    return getCreditQualityRiskWeight(parseCreditQuality(quality));
}

// MAR 22.24 - Securitization risk weight by seniority and credit quality
double getSecNonCtpRiskWeight(const std::string& seniority, const std::string& creditQuality) {
    CreditQuality quality = parseCreditQuality(creditQuality);
    bool isSenior = (seniority == "SENIOR");

    switch (quality) {
        case CreditQuality::AAA:
            return 0.012;
        case CreditQuality::AA_Plus:
            return 0.012;
        case CreditQuality::AA:
            return isSenior ? 0.02 : 0.024;
        case CreditQuality::AA_Minus:
            return isSenior ? 0.024 : 0.032;
        case CreditQuality::A_Plus:
            return isSenior ? 0.032 : 0.048;
        case CreditQuality::A:
            return isSenior ? 0.04 : 0.064;
        case CreditQuality::A_Minus:
            return isSenior ? 0.048 : 0.096;
        case CreditQuality::BBB_Plus:
            return isSenior ? 0.06 : 0.136;
        case CreditQuality::BBB:
            return isSenior ? 0.072 : 0.176;
        case CreditQuality::BBB_Minus:
            return isSenior ? 0.096 : 0.264;
        case CreditQuality::BB_Plus:
            return isSenior ? 0.112 : 0.376;
        case CreditQuality::BB:
            return isSenior ? 0.128 : 0.496;
        case CreditQuality::BB_Minus:
            return isSenior ? 0.16 : 0.6;
        case CreditQuality::B_Plus:
            return isSenior ? 0.2 : 0.72;
        case CreditQuality::B:
            return isSenior ? 0.248 : 0.84;
        case CreditQuality::B_Minus:
            return isSenior ? 0.304 : 0.904;
        case CreditQuality::CCC_Plus:
        case CreditQuality::CCC:
        case CreditQuality::CCC_Minus:
            return isSenior ? 0.368 : 1.0;
        case CreditQuality::D:
        case CreditQuality::Unrated:
            return 1.0;
        default:
            return 1.0;
    }
}

// Helper to parse tranche thickness safely
double parseTrancheThickness(const std::string& trancheStr) {
    if (trancheStr.empty()) {
        return 0.0;
    }
    try {
        return std::stod(trancheStr);
    } catch (const std::exception& e) {
        WLOG("parseTrancheThickness - Error parsing tranche thickness '"
             << trancheStr << "': " << e.what());
        return 0.0;
    }
}

// MAR 22.34 - DRC Sec Non-CTP: Risk weight (three-component approach)
double getDrcSecNonCtpRiskWeight(const drcBucketKey& key) {
    constexpr double SUPERVISORY_HAIRCUT = 0.15;
    constexpr double FIXED_COMPONENT = 0.08;
    const double component1 = SUPERVISORY_HAIRCUT * FIXED_COMPONENT; // 1.2%

    double baseRiskWeight = getSecNonCtpRiskWeight(key.seniority, key.creditQuality);
    double trancheThickness = parseTrancheThickness(key.trancheThickness);
    double component2 = baseRiskWeight * (1.0 - trancheThickness);

    double component3 = getSecNonCtpRiskWeight("SENIOR", key.creditQuality);

    return std::max({component1, component2, component3});
}

// Pre-group JTD data by bucket -> qualifier -> quality -> seniority -> amount
// Returns: bucket -> qualifier -> quality -> seniority_str -> amount
using PreGroupedData = std::map<std::string, std::map<std::string, std::map<std::string, std::map<std::string, double>>>>;

PreGroupedData preGroupByBucket(const std::map<drcBucketKey, double>& jtdResults) {
    PreGroupedData grouped;
    for (const auto& [key, amount] : jtdResults) {
        grouped[key.bucket][key.qualifier][key.creditQuality][key.seniority] += amount;
    }
    return grouped;
}

// Calculate JTD long and short with seniority waterfall from pre-grouped data
std::pair<double, double> calculateJtdForQualityWaterfall(
    const std::map<std::string, double>& seniorityAmounts,
    QuantLib::Size drcNsVariant) {

    auto seniorityTypes = getSeniorityHierarchy(drcNsVariant);

    std::vector<double> amounts;
    amounts.reserve(seniorityTypes.size());

    for (const auto& seniority : seniorityTypes) {
        const std::string senStr = toString(seniority);
        auto it = seniorityAmounts.find(senStr);
        amounts.push_back(it != seniorityAmounts.end() ? it->second : 0.0);
    }

    // MAR 22.19(1) - Calculate JTD long and short with seniority waterfall
    double jtdLong = 0.0;
    for (const auto& amount : amounts) {
        jtdLong = std::max(0.0, jtdLong + amount);
    }

    double jtdShort = 0.0;
    for (auto it = amounts.rbegin(); it != amounts.rend(); ++it) {
        jtdShort = std::min(0.0, jtdShort + *it);
    }

    return {jtdLong, jtdShort};
}

} // anonymous namespace

DrcCapitalCalculator::DrcCapitalCalculator(const QuantLib::ext::shared_ptr<FrtbRiskWeights>& riskWeights,
                                           QuantLib::Size drcNsVariant, bool drcScDecomposition)
    : riskWeights_(riskWeights), drcNsVariant_(drcNsVariant), drcScDecomposition_(drcScDecomposition) {}

std::map<BucketKey, double> DrcCapitalCalculator::calculate(
    const std::map<drcBucketKey, double>& jtdResults) const {

    if (jtdResults.empty()) {
        WLOG("DrcCapitalCalculator::calculate - No JTD results provided, returning empty capital results");
        return {};
    }

    auto split = splitJtdByType(jtdResults);

    std::map<BucketKey, double> results;

    // MAR 22.9-22.26 - DRC Non-Securitization
    if (!split.drcNonSec.empty()) {
        auto nonSecResults = calculateDrcNonSecCapital(split.drcNonSec);
        results.insert(nonSecResults.begin(), nonSecResults.end());
    }

    // MAR 22.27-22.35 - DRC Securitization Non-CTP
    if (!split.drcSecNonCtp.empty()) {
        auto secNonCtpResults = calculateDrcSecNonCtpCapital(split.drcSecNonCtp);
        results.insert(secNonCtpResults.begin(), secNonCtpResults.end());
    }

    // MAR 22.36-22.45 - DRC Securitization CTP
    if (!split.drcSecCtp.empty()) {
        auto secCtpResults = calculateDrcSecCtpCapital(split.drcSecCtp);
        results.insert(secCtpResults.begin(), secCtpResults.end());
    }

    return results;
}

SplitJtdResults DrcCapitalCalculator::splitJtdByType(const std::map<drcBucketKey, double>& jtdResults) const {
    SplitJtdResults split;

    for (const auto& [key, amount] : jtdResults) {
        if (key.riskClass == FrtbParameters::RiskClass::DRCNonSec) {
            split.drcNonSec[key] = amount;
        } else if (key.riskClass == FrtbParameters::RiskClass::DRCSecNonCTP) {
            split.drcSecNonCtp[key] = amount;
        } else if (key.riskClass == FrtbParameters::RiskClass::DRCSecCTP) {
            split.drcSecCtp[key] = amount;
        }
    }

    return split;
}

std::map<BucketKey, double> DrcCapitalCalculator::calculateDrcNonSecCapital(
    const std::map<drcBucketKey, double>& jtdResults) const {

    std::map<BucketKey, double> drcCapitalResults;

    // Single O(N) pass: pre-group data by bucket -> qualifier -> quality -> seniority
    auto grouped = preGroupByBucket(jtdResults);

    double totalCapital = 0.0;

    // MAR 22.22 - Process each DRC Non-Sec bucket
    for (const auto& bucketEnum : DRC_NON_SEC_BUCKETS) {
        std::string bucket = toString(bucketEnum);

        double bucketCapital = 0.0;
        auto bucketIt = grouped.find(bucket);
        if (bucketIt != grouped.end()) {
            bucketCapital = calculateDrcNonSecBucketCapital(
                bucketIt->second, bucket, drcCapitalResults);
        }

        totalCapital += bucketCapital;

        drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty, FrtbParameters::RiskClass::DRCNonSec,
                          FrtbParameters::CapitalRequirement::DRC, bucket}] = bucketCapital;
    }

    drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty,
        FrtbParameters::RiskClass::DRCNonSec,
        FrtbParameters::CapitalRequirement::DRC,
        "ALL"}] = totalCapital;

    return drcCapitalResults;
}

double DrcCapitalCalculator::calculateDrcNonSecBucketCapital(
    const std::map<std::string, std::map<std::string, std::map<std::string, double>>>& bucketData,
    const std::string& bucket,
    std::map<BucketKey, double>& qualifierResults) const {

    double jtdLongTotal = 0.0;
    double jtdShortTotal = 0.0;
    double jtdLongRwTotal = 0.0;
    double jtdShortRwTotal = 0.0;

    // Iterate pre-grouped data: qualifier -> quality -> seniority -> amount
    for (const auto& [qualifier, qualityMap] : bucketData) {
        double jtdLongQualifier = 0.0;
        double jtdShortQualifier = 0.0;

        for (const auto& [quality, seniorityMap] : qualityMap) {
            auto [jtdLong, jtdShort] = calculateJtdForQualityWaterfall(seniorityMap, drcNsVariant_);

            double rw = getCreditQualityRiskWeight(quality);

            jtdLongQualifier += rw * jtdLong;
            jtdShortQualifier += rw * jtdShort;

            jtdLongTotal += jtdLong;
            jtdShortTotal += jtdShort;
        }

        double qualifierCapital = 0.0;
        if (jtdLongQualifier != 0.0 || jtdShortQualifier != 0.0) {
            const double hbr = calculateHbr(jtdLongQualifier, jtdShortQualifier);
            qualifierCapital = applyHbr(jtdLongQualifier, jtdShortQualifier, hbr);
        }

        qualifierResults[{FrtbParameters::CorrelationScenario::Empty, FrtbParameters::RiskClass::DRCNonSec,
                         FrtbParameters::CapitalRequirement::DRC, qualifier}] += qualifierCapital;

        jtdLongRwTotal += jtdLongQualifier;
        jtdShortRwTotal += jtdShortQualifier;
    }

    const double hbr = calculateHbr(jtdLongTotal, jtdShortTotal);
    const double capital = applyHbr(jtdLongRwTotal, jtdShortRwTotal, hbr);

    return capital;
}

std::map<BucketKey, double> DrcCapitalCalculator::calculateDrcSecNonCtpCapital(
    const std::map<drcBucketKey, double>& jtdResults) const {

    std::map<BucketKey, double> drcCapitalResults;

    std::set<std::string> uniqueBuckets;
    for (const auto& [key, _] : jtdResults) {
        uniqueBuckets.insert(key.bucket);
    }

    double totalDrcSecNonCTPCapital = 0.0;

    for (const auto& bucket : uniqueBuckets) {
        double bucketCapital = calculateDrcSecNonCtpBucketCapital(jtdResults, bucket);

        totalDrcSecNonCTPCapital += bucketCapital;

        drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty, FrtbParameters::RiskClass::DRCSecNonCTP,
                          FrtbParameters::CapitalRequirement::DRC, bucket}] = bucketCapital;
    }

    drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty,
        FrtbParameters::RiskClass::DRCSecNonCTP,
        FrtbParameters::CapitalRequirement::DRC, "ALL"}] = totalDrcSecNonCTPCapital;

    return drcCapitalResults;
}

double DrcCapitalCalculator::calculateDrcSecNonCtpBucketCapital(
    const std::map<drcBucketKey, double>& jtdResults,
    const std::string& bucket) const {

    double jtdLongTotal = 0.0;
    double jtdShortTotal = 0.0;
    double jtdLongRwTotal = 0.0;
    double jtdShortRwTotal = 0.0;

    for (const auto& [key, amount] : jtdResults) {
        if (key.bucket == bucket) {
            double riskWeight = getDrcSecNonCtpRiskWeight(key);
            double rwAmount = amount * riskWeight;

            if (amount > 0) {
                jtdLongTotal += amount;
                jtdLongRwTotal += rwAmount;
            } else {
                jtdShortTotal += amount;
                jtdShortRwTotal += rwAmount;
            }
        }
    }

    double hbr = calculateHbr(jtdLongTotal, jtdShortTotal);
    double bucketCapital = applyHbr(jtdLongRwTotal, jtdShortRwTotal, hbr);

    return bucketCapital;
}

std::map<drcBucketKey, DrcSecCtpTrancheData> DrcCapitalCalculator::groupDrcSecCtpByTranche(
    const std::map<drcBucketKey, double>& jtdResults) const {

    std::map<drcBucketKey, DrcSecCtpTrancheData> trancheData;

    for (const auto& [key, amount] : jtdResults) {
        std::string effectiveBucket = key.bucket;
        if (key.qualifier.empty() && !key.label1.empty()) {
            if (!drcScDecomposition_) {
                effectiveBucket = "Issuer " + key.label1;
            }
        }

        drcBucketKey groupKey;

        if (drcScDecomposition_) {
            // DECOMPOSITION APPROACH: group by [Bucket, Label1, CreditQuality]
            groupKey = drcBucketKey{
                key.riskClass,
                effectiveBucket,
                "",
                key.creditQuality,
                "",
                key.label1,
                ""
            };
        } else {
            // BANKING BOOK APPROACH: apply risk weight BEFORE grouping (MAR 22.42-22.43)
            double rw = 0.0;
            const std::string& bbRw = drcCtpBankingBookRw(key);
            if (!bbRw.empty()) {
                try {
                    rw = std::stod(bbRw);
                } catch (...) {
                    WLOG("Failed to parse bb_rw: " << bbRw);
                }
            } else {
                rw = getCreditQualityRiskWeight(key.creditQuality);
            }

            // Group by [Bucket, Qualifier(Series), Label2(Tranche/Type)]
            const std::string& label2 = drcCtpLabel2(key);
            groupKey = drcBucketKey{
                key.riskClass,
                effectiveBucket,
                key.qualifier,
                "",
                label2,
                "",
                ""
            };

            if (amount >= 0) {
                trancheData[groupKey].longJtd += amount;
                trancheData[groupKey].rwNetL += amount * rw;
            } else {
                trancheData[groupKey].shortJtd += amount;
                trancheData[groupKey].rwNetS += amount * rw;
            }
            continue;
        }

        // For decomposition approach: just accumulate JTD amounts
        if (amount >= 0) {
            trancheData[groupKey].longJtd += amount;
        } else {
            trancheData[groupKey].shortJtd += amount;
        }
    }

    // For decomposition approach: calculate risk-weighted NET amounts
    if (drcScDecomposition_) {
        for (auto& [groupKey, data] : trancheData) {
            double netAmount = data.longJtd + data.shortJtd;
            double netL = std::max(0.0, netAmount);
            double netS = std::min(0.0, netAmount);

            double rw = getCreditQualityRiskWeight(groupKey.creditQuality);

            data.rwNetL = netL * rw;
            data.rwNetS = netS * rw;
        }
    }

    return trancheData;
}

double DrcCapitalCalculator::calculateDrcSecCtpPortfolioHbr(
    const std::map<drcBucketKey, DrcSecCtpTrancheData>& trancheData) const {

    double portfolioNetL = 0.0;
    double portfolioNetS = 0.0;

    for (const auto& [groupKey, data] : trancheData) {
        double longJtd = std::max(0.0, data.longJtd);
        double shortJtd = std::min(0.0, data.shortJtd);

        double netAmount = longJtd + shortJtd;
        double netL = std::max(0.0, netAmount);
        double netS = std::min(0.0, netAmount);

        portfolioNetL += netL;
        portfolioNetS += netS;
    }

    return calculateHbr(portfolioNetL, portfolioNetS);
}

double DrcCapitalCalculator::calculateDrcSecCtpBucketCapital(
    const std::map<drcBucketKey, DrcSecCtpTrancheData>& trancheData,
    const std::string& bucket,
    double portfolioHbr) const {

    double bucketCapital = 0.0;

    for (const auto& [groupKey, data] : trancheData) {
        if (groupKey.bucket != bucket) {
            continue;
        }

        double rwNetL = data.rwNetL;
        double rwNetS = data.rwNetS;

        double trancheCapital = applyHbr(rwNetL, rwNetS, portfolioHbr);
        bucketCapital += trancheCapital;
    }

    return bucketCapital;
}

std::map<BucketKey, double> DrcCapitalCalculator::calculateDrcSecCtpCapital(
    const std::map<drcBucketKey, double>& jtdResults) const {

    std::map<BucketKey, double> drcCapitalResults;

    auto trancheData = groupDrcSecCtpByTranche(jtdResults);

    // MAR 22.44 - Portfolio-wide HBR
    double portfolioHbr = calculateDrcSecCtpPortfolioHbr(trancheData);

    std::set<std::string> uniqueBuckets;
    for (const auto& [key, _] : trancheData) {
        uniqueBuckets.insert(key.bucket);
    }

    double totalDrcSecCTPCapital = 0.0;

    for (const auto& bucket : uniqueBuckets) {
        double bucketCapital = calculateDrcSecCtpBucketCapital(trancheData, bucket, portfolioHbr);

        totalDrcSecCTPCapital += std::max(0.0, bucketCapital) + 0.5 * std::min(0.0, bucketCapital); // MAR 22.45

        drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty, FrtbParameters::RiskClass::DRCSecCTP,
                          FrtbParameters::CapitalRequirement::DRC, bucket}] = bucketCapital;
    }

    drcCapitalResults[{FrtbParameters::CorrelationScenario::Empty,
        FrtbParameters::RiskClass::DRCSecCTP,
                       FrtbParameters::CapitalRequirement::DRC, "ALL"}] = std::max(0.0, totalDrcSecCTPCapital); // MAR 22.45

    return drcCapitalResults;
}

} // namespace analytics
} // namespace oreplus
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

/*! \file orea/frtb/frtbdrc.hpp
    \brief FRTB DRC (Default Risk Charge) calculation
    \ingroup frtb
*/

#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>
#include <ql/types.hpp>
#include <ql/shared_ptr.hpp>
#include <orea/frtb/frtbparameters.hpp>

namespace ore {
namespace analytics {

// Forward declarations
struct BucketKey;
struct drcBucketKey;
class FrtbRiskWeights;

//! DRC Non-Securitization bucket types (MAR 22.5)
enum class DrcNonSecBucket {
    Corporates,
    Sovereigns,
    LocalGovernments
};

//! Credit quality ratings (MAR 22.12, 22.24)
enum class CreditQuality {
    AAA,
    AA_Plus,
    AA,
    AA_Minus,
    A_Plus,
    A,
    A_Minus,
    BBB_Plus,
    BBB,
    BBB_Minus,
    BB_Plus,
    BB,
    BB_Minus,
    B_Plus,
    B,
    B_Minus,
    CCC_Plus,
    CCC,
    CCC_Minus,
    CC,
    C,
    D,
    Unrated,
    Defaulted,
    ZeroRw
};

//! Seniority types for DRC calculations (MAR 22.14, 22.16)
enum class Seniority {
    Covered,
    Senior,
    NonSenior,
    Equity
};

//! Convert DrcNonSecBucket enum to string
std::string toString(DrcNonSecBucket bucket);

//! Convert string to DrcNonSecBucket enum
DrcNonSecBucket parseDrcNonSecBucket(const std::string& str);

//! Convert CreditQuality enum to string
std::string toString(CreditQuality quality);

//! Convert string to CreditQuality enum
CreditQuality parseCreditQuality(const std::string& str);

//! Convert Seniority enum to string
std::string toString(Seniority seniority);

//! Convert string to Seniority enum
Seniority parseSeniority(const std::string& str);

//! Get seniority types based on DRC variant
std::vector<Seniority> getSeniorityHierarchy(QuantLib::Size drcNsVariant);

//! In CTP banking book context, trancheThickness holds the bb_rw from CRIF
const std::string& drcCtpBankingBookRw(const drcBucketKey& k);

//! In CTP context, the seniority field holds label2 from CRIF
const std::string& drcCtpLabel2(const drcBucketKey& k);

//! Tranche data for DRC Sec CTP calculations
struct DrcSecCtpTrancheData {
    double longJtd = 0.0;
    double shortJtd = 0.0;
    double netL = 0.0;
    double netS = 0.0;
    double rwNetL = 0.0;
    double rwNetS = 0.0;
};

//! Result of splitting JTD by type
struct SplitJtdResults {
    std::map<drcBucketKey, double> drcNonSec;
    std::map<drcBucketKey, double> drcSecNonCtp;
    std::map<drcBucketKey, double> drcSecCtp;
};

/*! \brief Class-based DRC capital calculator aligned with FrtbCurvatureCalculator pattern.
    \ingroup frtb

    Wraps all DRC capital calculation logic (Non-Sec, Sec Non-CTP, Sec CTP) and
    delegates risk weight lookups to FrtbRiskWeights.
*/
class DrcCapitalCalculator {
public:
    DrcCapitalCalculator(const QuantLib::ext::shared_ptr<FrtbRiskWeights>& riskWeights,
                         QuantLib::Size drcNsVariant, bool drcScDecomposition);

    //! Main entry point: calculate DRC capital for all types
    std::map<BucketKey, double> calculate(const std::map<drcBucketKey, double>& jtdResults) const;

private:
    QuantLib::ext::shared_ptr<FrtbRiskWeights> riskWeights_;
    QuantLib::Size drcNsVariant_;
    bool drcScDecomposition_;

    //! Split JTD results by risk class
    SplitJtdResults splitJtdByType(const std::map<drcBucketKey, double>& jtdResults) const;

    //! Calculate capital for DRC Non-Securitization
    std::map<BucketKey, double> calculateDrcNonSecCapital(
        const std::map<drcBucketKey, double>& jtdResults) const;

    //! Calculate capital for a specific DRCNonSec bucket using pre-grouped data
    double calculateDrcNonSecBucketCapital(
        const std::map<std::string, std::map<std::string, std::map<std::string, double>>>& bucketData,
        const std::string& bucket,
        std::map<BucketKey, double>& qualifierResults) const;

    //! Calculate capital for DRC Securitization Non-CTP
    std::map<BucketKey, double> calculateDrcSecNonCtpCapital(
        const std::map<drcBucketKey, double>& jtdResults) const;

    //! Calculate capital for a specific DRCSecNonCTP bucket
    double calculateDrcSecNonCtpBucketCapital(
        const std::map<drcBucketKey, double>& jtdResults,
        const std::string& bucket) const;

    //! Calculate capital for DRC Securitization CTP
    std::map<BucketKey, double> calculateDrcSecCtpCapital(
        const std::map<drcBucketKey, double>& jtdResults) const;

    //! Group JTD results by tranche for CTP calculation
    std::map<drcBucketKey, DrcSecCtpTrancheData> groupDrcSecCtpByTranche(
        const std::map<drcBucketKey, double>& jtdResults) const;

    //! Calculate portfolio-wide HBR for CTP
    double calculateDrcSecCtpPortfolioHbr(
        const std::map<drcBucketKey, DrcSecCtpTrancheData>& trancheData) const;

    //! Calculate capital for a specific CTP bucket using portfolio-wide HBR
    double calculateDrcSecCtpBucketCapital(
        const std::map<drcBucketKey, DrcSecCtpTrancheData>& trancheData,
        const std::string& bucket,
        double portfolioHbr) const;
};

//! Calculate Hedging Benefit Ratio (HBR)
//! Formula: HBR = longTotal / (longTotal + |shortTotal|)
double calculateHbr(double longTotal, double shortTotal);

//! Apply HBR to calculate capital
//! Formula: capital = longRw + hbr * shortRw
double applyHbr(double longRw, double shortRw, double hbr);

} // namespace analytics
} // namespace oreplus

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

#pragma once

#include <map>
#include <orea/simm/crifrecord.hpp>
#include <ql/math/matrix.hpp>
#include <ql/types.hpp>
#include <vector>

namespace ore {
namespace analytics {

struct FrtbParameters {
    // Regulation parameters enum (shared by FrtbRiskWeights and FrtbCorrelationParameters)
    enum class RegulationParameters {
        BCBS,
        CRR2
    };

    enum class CorrelationScenario { Empty, Low, Medium, High, TOTAL };
    enum class RiskClass {
        Empty,
        GIRR,
        CSRNonSec,
        CSRNonCorrNonCRT,
        CSRCorrCTP,
        Equity,
        Commodity,
        FX,
        DRCNonSec,
        DRCSecNonCTP,
        DRCSecCTP,
        RRAO_1_PERCENT,
        RRAO_01_PERCENT,
        TOTAL
    };
    enum class CapitalRequirement { Empty, Delta, Curvature, Vega, DRC, RRAO, TOTAL };

    static const std::vector<CorrelationScenario> requiredScenarios;
    static const std::vector<RiskClass> riskClasses;
    static const std::vector<CapitalRequirement> capitalRequirements;
    static const std::vector<std::string> GIRRBucketLabels;
    static const std::vector<std::string> EquityBucketLabels;
};

class FrtbCorrelationParameters {
public:
    explicit FrtbCorrelationParameters(FrtbParameters::RegulationParameters regulationParameters = FrtbParameters::RegulationParameters::BCBS);
    double intraBucketCorrelation(FrtbParameters::CapitalRequirement capReq, FrtbParameters::RiskClass riskClass,
                                  const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                  const ore::analytics::CrifRecord& record2, FrtbParameters::CorrelationScenario scenario) const;
    double crossBucketCorrelation(FrtbParameters::CapitalRequirement capReq, FrtbParameters::RiskClass riskClass,
                                  const std::string& bucket1, const std::string& bucket2,
                                  FrtbParameters::CorrelationScenario scenario) const;

private:
    std::string baseCurrency_;
    FrtbParameters::RegulationParameters regulationParameters_;
    std::map<std::string, QuantLib::Real> intraBucketCorrelationsCommodity_;                        //[Bucket]
    std::map<std::string, std::map<std::string, QuantLib::Real>> intraBucketCorrelationsGIRR_;      //[Tenor1][Tenor2]
    std::map<std::string, QuantLib::Real> intraBucketCorrelationsEquity_;                           //[Bucket]
    std::map<FrtbParameters::RiskClass, QuantLib::Real> crossBucketCorrelations_;                   //[RiskClass]
    std::map<std::string, std::map<std::string, QuantLib::Real>> crossBucketCorrelationsEquity_;    //[Bucket1][Bucket2]
    std::map<std::string, std::map<std::string, QuantLib::Real>> crossBucketCorrelationsCSRNonSec_; //[Bucket1][Bucket2]

    double girrDeltaIntraBucketCorrelation(const std::string& tenor1, const std::string& tenor2,
                                           const std::string& curve1, const std::string& curve2) const;
    double girrDeltaIntraBucketCorrelation(const ore::analytics::CrifRecord& record1, const ore::analytics::CrifRecord& record2) const;

    double commodityDeltaIntraBucketCorrelation(const std::string& bucket, const std::string& underlying1,
                                                const std::string& underlying2, const std::string& tenor1,
                                                const std::string& tenor2, const std::string& deliveryLocation1,
                                                const std::string& deliveryLocation2) const;
    double commodityDeltaIntraBucketCorrelation(const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                                const ore::analytics::CrifRecord& record2) const;

    double equityDeltaIntraBucketCorrelation(const std::string& bucket, const std::string& underlying1,
                                             const std::string& underlying2, const std::string& spotRepo1,
                                             const std::string& spotRepo2) const;
    double equityDeltaIntraBucketCorrelation(const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                             const ore::analytics::CrifRecord& record2) const;

    double creditNonSecuritizationIntraBucketCorrelation(const std::string& bucket, const std::string& underlying1,
                                                        const std::string& underlying2, const std::string& tenor1,
                                                        const std::string& tenor2, const std::string& spreadType1,
                                                        const std::string& spreadType2) const;
    double creditNonSecuritizationIntraBucketCorrelation(const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                                        const ore::analytics::CrifRecord& record2) const;

    double creditCorrelationTradingPortfolioIntraBucketCorrelation(const std::string& bucket, const std::string& underlying1,
                                                        const std::string& underlying2, const std::string& tenor1,
                                                        const std::string& tenor2, const std::string& spreadType1,
                                                        const std::string& spreadType2) const;
    double creditCorrelationTradingPortfolioIntraBucketCorrelation(const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                                        const ore::analytics::CrifRecord& record2) const;

    double creditSecuritizationExCTPIntraBucketCorrelation(const std::string& bucket, const std::string& underlying1,
                                                      const std::string& underlying2, const std::string& tenor1,
                                                      const std::string& tenor2, const std::string& spreadType1,
                                                      const std::string& spreadType2) const;
    double creditSecuritizationExCTPIntraBucketCorrelation(const std::string& bucket, const ore::analytics::CrifRecord& record1,
                                                      const ore::analytics::CrifRecord& record2) const;

    double computeRhoDeltaForVegaCorrelation(FrtbParameters::RiskClass riskClass, const std::string& bucket,
                                             const ore::analytics::CrifRecord& record1, const ore::analytics::CrifRecord& record2) const;

    double computeRhoOptionMaturity(const ore::analytics::CrifRecord& record1, const ore::analytics::CrifRecord& record2) const;

    double computeRhoUnderlyingExpiry(const ore::analytics::CrifRecord& record1,
                                                                 const ore::analytics::CrifRecord& record2) const;

    double applyScenarioToCorrelation(QuantLib::Real rho, FrtbParameters::CorrelationScenario scenario) const;

    bool isAdjunctEurPair(const std::string& currency1, const std::string& currency2) const;
};



//! Write FrtbCorrelationScenario to stream
std::ostream& operator<<(std::ostream& os, const FrtbParameters::CorrelationScenario scenario);

//! Write FrtbRiskClass to stream
std::ostream& operator<<(std::ostream& os, const FrtbParameters::RiskClass rc);

//! Write FrtbCapitalRequirement to stream
std::ostream& operator<<(std::ostream& os, const FrtbParameters::CapitalRequirement capReq);

//! Convert text to FrtbParameters::CorrelationScenario
FrtbParameters::CorrelationScenario parseFrtbCorrelationScenario(const std::string& s);

//! Convert text to RiskClass
FrtbParameters::RiskClass parseFrtbRiskClass(const std::string& str);

//! Convert text to RiskClass
FrtbParameters::CapitalRequirement parseFrtbCapitalRequirements(const std::string& str);


//! Derive riskclass and capital requirement from frtb risk type
std::pair<FrtbParameters::RiskClass, FrtbParameters::CapitalRequirement>
riskTypeToRiskClassAndCapitalReq(ore::analytics::CrifRecord::RiskType rt);

ore::analytics::CrifRecord::RiskType riskTypeFromRiskClassAndCapitalRequirement(FrtbParameters::RiskClass rc,
                                                                    FrtbParameters::CapitalRequirement capReq);



} // namespace analytics
} // namespace oreplus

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

#include <orea/frtb//frtbparameters.hpp>
#include <ql/time/date.hpp>

namespace ore {
namespace analytics {

// Maybe implement reading the risk weights form a config file;
class FrtbRiskWeights {
public:
    // Use shared enum from FrtbParameters
    using RegulationParameters = FrtbParameters::RegulationParameters;

    // Constructor accepting enum
    //! applyMAR21_44 gates the GIRR sqrt(2) delta adjustment, applyMAR21_88 the FX one
    explicit FrtbRiskWeights(const std::string& baseCurrency,
                             RegulationParameters regulationParameters = RegulationParameters::BCBS,
                             bool applyMAR21_44 = true, bool applyMAR21_88 = true);

    double riskWeight(FrtbParameters::CapitalRequirement capReq, FrtbParameters::RiskClass riskClass,
                      const ore::analytics::CrifRecord& record) const;

    double maxRiskWeight(FrtbParameters::RiskClass riskClass) const;

    double drcSecNonCTPRiskWeight(const ore::analytics::CrifRecord& record, const QuantLib::Date& aod) const;

private:
    std::string baseCurrency_;
    RegulationParameters regulationParameters_;
    bool applyMAR21_44_;
    bool applyMAR21_88_;
    static const double fxRiskWeight_;
    std::map<FrtbParameters::RiskClass, std::map<std::string, double>> weights_;

    double girrDeltaRiskWeight(const std::string& currency, const std::string& tenor) const;

    double fxDeltaRiskWeight(const std::string& currency) const;

    double equityDeltaRiskWeight(const std::string& bucket, const std::string& spotRepoFlag) const;

    double commodityDeltaRiskWeight(const std::string bucket) const;

    double creditNonSecRiskWeight(const std::string& bucket, const std::string bondCdsFlag,
                                  const std::string creditQuality) const;
    double creditCorrCTPRiskWeight(const std::string& bucket, const std::string bondCdsFlag,
                                   const std::string creditQuality) const;
    double creditSecNonCTPRiskWeight(const std::string& bucket) const;

    double drcNonSecRiskWeight(const std::string& creditQuality) const;

    //! DRC credit quality risk weight (MAR 22.12) - delegates to central table
    double drcCreditQualityRiskWeight(const std::string& creditQuality) const;

    //! DRC Sec Non-CTP risk weight by seniority and credit quality (MAR 22.24)
    double drcSecNonCtpRiskWeight(const std::string& seniority, const std::string& creditQuality) const;

    double equityVegaRiskWeight(const std::string& bucket) const;

    double mar21_52rule(bool isNonSecuritization, const std::string& bucket, const std::string bondCdsFlag,
                        const std::string creditQuality) const;

    double getRiskWeight(FrtbParameters::RiskClass riskClass, const std::string& bucket) const;


};

} // namespace analytics
} // namespace oreplus

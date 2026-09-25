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
#include <orea/scenario/stressscenariodata.hpp>
#include <ored/portfolio/portfolio.hpp>
#include <ored/report/csvreport.hpp>
#include <ored/report/inmemoryreport.hpp>
#include <ored/report/report.hpp>
#include <orea/simm/crif.hpp>
#include <orea/frtb//frtbparameters.hpp>
#include <orea/frtb//frtbriskweights.hpp>

namespace ore {
namespace analytics {

struct BucketKey {
    FrtbParameters::CorrelationScenario scenario = FrtbParameters::CorrelationScenario::Empty;
    FrtbParameters::RiskClass riskClass = FrtbParameters::RiskClass::Empty;
    FrtbParameters::CapitalRequirement capitalRequirement = FrtbParameters::CapitalRequirement::Empty;
    std::string bucket;

    bool operator<(const BucketKey& other) const {
        return std::tie(scenario, riskClass, capitalRequirement, bucket) <
               std::tie(other.scenario, other.riskClass, other.capitalRequirement, other.bucket);
    }

    bool operator==(const BucketKey& other) const {
        return std::tie(scenario, riskClass, capitalRequirement, bucket) ==
               std::tie(other.scenario, other.riskClass, other.capitalRequirement, other.bucket);
    }
};

struct drcBucketKey {
    FrtbParameters::RiskClass riskClass = FrtbParameters::RiskClass::Empty;
    std::string bucket;
    std::string qualifier;
    std::string creditQuality;
    std::string seniority;
    std::string label1;
    std::string trancheThickness;

    bool operator<(const drcBucketKey& other) const {
        return std::tie(riskClass, bucket, qualifier, creditQuality, seniority, label1, trancheThickness) <
               std::tie(other.riskClass, other.bucket, other.qualifier, other.creditQuality, other.seniority, other.label1, other.trancheThickness);
    }

    bool operator==(const drcBucketKey& other) const {
        return std::tie(riskClass, bucket, qualifier, creditQuality, seniority, label1, trancheThickness) ==
               std::tie(other.riskClass, other.bucket, other.qualifier, other.creditQuality, other.seniority, other.label1, other.trancheThickness);
    }
};

class FrtbSensiBasedCapitalResults {
public:
    FrtbSensiBasedCapitalResults(const std::map<BucketKey, double>& results) : results_(results){};
    void writeReport(QuantLib::ext::shared_ptr<ore::data::Report> frtbReport) const;
private:
    std::string baseCurrency_;
    std::map<BucketKey, double> results_;
};

class FrtbRraoCapitalResults {
public:
    FrtbRraoCapitalResults(const std::map<BucketKey, double>& rraoResults) : rraoResults_(rraoResults){};
    void writeReport(QuantLib::ext::shared_ptr<ore::data::Report> frtbRraoReport) const;
private:
    std::string baseCurrency_;
    std::map<BucketKey, double> rraoResults_;
};

class FrtbDrcCapitalResults {
    public:
        FrtbDrcCapitalResults(const std::map<BucketKey, double>& drcResults) : drcResults_(drcResults){};
        void writeReport(QuantLib::ext::shared_ptr<ore::data::Report> frtbDrcReport) const;

    private:
        std::string baseCurrency_;
        std::map<BucketKey, double> drcResults_;
    };

class FrtbCalculator {
public:
    FrtbCalculator(const QuantLib::ext::shared_ptr<FrtbRiskWeights>& riskWeights,
                   const QuantLib::ext::shared_ptr<FrtbCorrelationParameters>& correlations,
                   FrtbParameters::RegulationParameters regulationParameters,
                   QuantLib::Size drcNsVariant = 1,
                   bool drcScDecomposition = true);

    struct BucketedCrifRecords {
        struct Curvature {
            std::vector<ore::analytics::CrifRecord> upShift;
            std::vector<ore::analytics::CrifRecord> downShift;
        };

        std::map<BucketKey, std::vector<ore::analytics::CrifRecord>> nonCurvatureRecords;
        std::map<BucketKey, Curvature> curvatureRecords;
        std::map<BucketKey, std::vector<ore::analytics::CrifRecord>> rraoRecords;
        std::map<BucketKey, std::vector<ore::analytics::CrifRecord>> drcNonSecRecords;
        std::map<BucketKey, std::vector<ore::analytics::CrifRecord>> drcSecNonCtpRecords;
        std::map<BucketKey, std::vector<ore::analytics::CrifRecord>> drcSecCtpRecords;
    };

    //! divide the crif into the relevant buckets and multiply the sensitivities with their risk weights
    BucketedCrifRecords splitCrifIntoRiskBuckets(const ore::analytics::Crif& crif) const;

    FrtbSensiBasedCapitalResults sensiBasedCapital(//const QuantLib::ext::shared_ptr<FrtbCrif>& crif,
                                                   const BucketedCrifRecords buckets,
                                                   const std::string& baseCcy) const;

    FrtbRraoCapitalResults rraoBasedCapital(//const QuantLib::ext::shared_ptr<FrtbCrif>& crif,
                                            const BucketedCrifRecords buckets,
                                            const std::string& baseCcy) const;

    FrtbDrcCapitalResults drcBasedCapital(const BucketedCrifRecords buckets,
                                          const std::string& baseCcy,
                                          const QuantLib::Date& aod) const;

private:
    struct IntraBucketResults {
        double kb = 0; // Capital
        double sb = 0; // Required for crossbucket aggregation
    };

    std::string baseCcy_;
    QuantLib::ext::shared_ptr<ore::data::Report> report_;
    QuantLib::ext::shared_ptr<FrtbRiskWeights> riskWeights_;
    QuantLib::ext::shared_ptr<FrtbCorrelationParameters> correlations_;
    FrtbParameters::RegulationParameters regulationParameters_;
    QuantLib::Size drcNsVariant_;
    bool drcScDecomposition_;

    //! Aggregatation of non curvature risk factors within the same bucket
    std::map<BucketKey, IntraBucketResults> intraBucket(const BucketedCrifRecords& buckets, FrtbParameters::CorrelationScenario scenario) const;

    //! Aggregatation of risk factors accross buckets within the same risk class and capital requirement
    std::map<BucketKey, double> crossBucket(const std::map<BucketKey, IntraBucketResults>& intrabucketResults, FrtbParameters::CorrelationScenario scenario) const;

    //! DRC-specific capital calculation for CSRNonCorrNonCRT (Securitization Non-CTP)
    std::map<BucketKey, double> calculateDrcCapital(const BucketedCrifRecords& buckets,
                                                   const QuantLib::Date& asOfDate,
                                                   FrtbParameters::CorrelationScenario scenario) const;

    std::map<BucketKey, double>
    sensiBasedCapitalByCapitalRequirement(const std::map<BucketKey, double>& crossBucketResults,
                                          FrtbParameters::CorrelationScenario scenario) const;

    std::pair<BucketKey, double> sensiBasedCapitalByScenario(const std::map<BucketKey, double>& capitalReqResults, FrtbParameters::CorrelationScenario scenario) const;

    IntraBucketResults computeKbSb(const BucketKey& key, const std::vector<ore::analytics::CrifRecord>& records) const;

    double crossBucketAggregation(FrtbParameters::RiskClass riskClass, FrtbParameters::CapitalRequirement capitalReq,
                                  const std::vector<std::string>& bucket, const std::vector<double>& Kb,
                                  const std::vector<double>& Sb, bool isCurvature,
                                  FrtbParameters::CorrelationScenario scenario) const;

    double getLgdForSeniority(const std::string& seniority) const;

    std::map<BucketKey, double> drcCapitalCalculator(const std::map<drcBucketKey, double>& jtdResults) const;

    std::map<drcBucketKey, double> drcJtdCalculator(const BucketedCrifRecords& buckets, const QuantLib::Date& aod) const;
};

} // namespace analytics
} // namespace oreplus

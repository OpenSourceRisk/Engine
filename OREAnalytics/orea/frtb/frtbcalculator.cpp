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
#include <orea/scenario/stressscenariodata.hpp>
#include <ored/portfolio/structuredconfigurationwarning.hpp>
#include <ored/portfolio/structuredtradewarning.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <orea/frtb/frtbcalculator.hpp>
#include <orea/frtb//frtbdrc.hpp>
#include <ql/time/daycounters/actualactual.hpp>

namespace ore {
namespace analytics {

static const std::string TOTAL_BUCKET = "Total";

FrtbCalculator::FrtbCalculator(const QuantLib::ext::shared_ptr<FrtbRiskWeights>& riskWeights,
                               const QuantLib::ext::shared_ptr<FrtbCorrelationParameters>& correlations,
                               FrtbParameters::RegulationParameters regulationParameters,
                               QuantLib::Size drcNsVariant,
                               bool drcScDecomposition)
    : riskWeights_(riskWeights), correlations_(correlations), regulationParameters_(regulationParameters),
      drcNsVariant_(drcNsVariant), drcScDecomposition_(drcScDecomposition) {}

FrtbCalculator::BucketedCrifRecords
FrtbCalculator::splitCrifIntoRiskBuckets(const ore::analytics::Crif& crif) const {
    BucketedCrifRecords results;
    for (auto sr = crif.cbegin(); sr != crif.cend();sr++){
        ore::analytics::CrifRecord r = sr->toCrifRecord();
        auto [riskClass, capReq] = riskTypeToRiskClassAndCapitalReq(r.riskType);
        // TODO: check if we really need to do that in this way, dont like to override the bucket with the
        // qualifer
        auto& bucket = (riskClass == FrtbParameters::RiskClass::FX || riskClass == FrtbParameters::RiskClass::GIRR)
                           ? r.qualifier
                           : r.bucket;
        if (!r.isEmpty() && capReq == FrtbParameters::CapitalRequirement::RRAO) {
            string suffix = (riskClass == FrtbParameters::RiskClass::RRAO_1_PERCENT) ? "1_PERCENT" : "01_PERCENT";
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, "RRAO_" + suffix};
            r.amountUsd *= riskWeights_->riskWeight(capReq, riskClass, r);
            results.rraoRecords[key].push_back(r);
        } else if (!r.isEmpty() && riskClass == FrtbParameters::RiskClass::DRCNonSec) {
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, bucket};
            results.drcNonSecRecords[key].push_back(r);
        } else if (!r.isEmpty() && riskClass == FrtbParameters::RiskClass::DRCSecNonCTP) {
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, bucket};
            results.drcSecNonCtpRecords[key].push_back(r);
        } else if (!r.isEmpty() && riskClass == FrtbParameters::RiskClass::DRCSecCTP) {
            // For DRC CTP, extract bucket name (before "/" if present) and trim spaces
            std::string ctpBucket = bucket;
            size_t slashPos = ctpBucket.find('/');
            if (slashPos != std::string::npos) {
                ctpBucket = ctpBucket.substr(0, slashPos);
                // Trim trailing spaces
                while (!ctpBucket.empty() && ctpBucket.back() == ' ') {
                    ctpBucket.pop_back();
                }
                r.bucket = ctpBucket; // Update the bucket in the record
            }
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, ctpBucket};
            results.drcSecCtpRecords[key].push_back(r);
        } else if (!r.isEmpty() && capReq != FrtbParameters::CapitalRequirement::Curvature) {
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, bucket};
            r.amountUsd *= riskWeights_->riskWeight(capReq, riskClass, r);
            results.nonCurvatureRecords[key].push_back(r);
        } else if (!r.isEmpty() && r.frtbCurveatureScenario() == ore::analytics::CrifRecord::CurvatureScenario::Up) {
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, bucket};
            r.amountUsd *= riskWeights_->riskWeight(capReq, riskClass, r);
            results.curvatureRecords[key].upShift.push_back(r);
        } else if (!r.isEmpty() && r.frtbCurveatureScenario() == ore::analytics::CrifRecord::CurvatureScenario::Down) {
            BucketKey key = {FrtbParameters::CorrelationScenario::Empty, riskClass, capReq, bucket};
            r.amountUsd *= riskWeights_->riskWeight(capReq, riskClass, r);
            results.curvatureRecords[key].downShift.push_back(r);
        } else {
            QL_FAIL("Unexpected risk factor");
        }
    }
    // Check if we have for each up-shift Curveature entry also and down shift scenerio.
    for (const auto& [bucket, records] : results.curvatureRecords) {
        QL_REQUIRE(records.downShift.size() == records.upShift.size(),
                   "Mismatch between numbers of upshift and downshift scenarios");
    }
    return results;
}

FrtbSensiBasedCapitalResults FrtbCalculator::sensiBasedCapital(const BucketedCrifRecords buckets,
                                                               const std::string& baseCcy) const {
    std::map<BucketKey, double> results;
    double maxCapital = QL_MIN_REAL;
    for (const auto& scenario : FrtbParameters::requiredScenarios) {
        auto intraBucketResults = intraBucket(buckets, scenario);
        // Insert the capital results
        for (const auto& [key, result] : intraBucketResults) {
            results[key] = result.kb;
        }
        auto crossBucketResults = crossBucket(intraBucketResults, scenario);
        results.insert(crossBucketResults.begin(), crossBucketResults.end());
        auto capReqResults = sensiBasedCapitalByCapitalRequirement(crossBucketResults, scenario);
        results.insert(capReqResults.begin(), capReqResults.end());
        auto total = sensiBasedCapitalByScenario(capReqResults, scenario);
        results[total.first] = total.second;
        maxCapital = std::max(maxCapital, total.second);
    }
    results[{FrtbParameters::CorrelationScenario::TOTAL, FrtbParameters::RiskClass::TOTAL,
             FrtbParameters::CapitalRequirement::TOTAL, TOTAL_BUCKET}] = maxCapital;

    return FrtbSensiBasedCapitalResults(results);
}

FrtbRraoCapitalResults FrtbCalculator::rraoBasedCapital(const BucketedCrifRecords buckets,
                                                        const std::string& baseCcy) const {
    std::map<BucketKey, double> rraoResults;
    double rraoCapital = 0;
    for (const auto& [key, records] : buckets.rraoRecords) {
        for (auto it = records.begin(); it != records.end(); ++it) {
            rraoResults[{FrtbParameters::CorrelationScenario::TOTAL, key.riskClass, key.capitalRequirement,
                         key.bucket}] += it->amountUsd;
            rraoCapital += it->amountUsd;
        }
    }
    rraoResults[{FrtbParameters::CorrelationScenario::TOTAL, FrtbParameters::RiskClass::TOTAL,
             FrtbParameters::CapitalRequirement::RRAO, TOTAL_BUCKET}] = rraoCapital;

    return FrtbRraoCapitalResults(rraoResults);
}

FrtbDrcCapitalResults FrtbCalculator::drcBasedCapital(const BucketedCrifRecords buckets, const std::string& baseCcy,
                                                      const QuantLib::Date& aod) const {
    std::map<BucketKey, double> drcResults;

    // need to do the JTD calculation here
    auto drcJtdResults = drcJtdCalculator(buckets, aod);
    // now convert this into the corresponding capital results
    auto drcCapitalResults = drcCapitalCalculator(drcJtdResults);
    drcResults.insert(drcCapitalResults.begin(), drcCapitalResults.end());

    return FrtbDrcCapitalResults(drcResults);
}

std::map<BucketKey, double> FrtbCalculator::drcCapitalCalculator(
    const std::map<drcBucketKey, double>& jtdResults) const {

    // Delegate to DrcCapitalCalculator class
    DrcCapitalCalculator drcCalc(riskWeights_, drcNsVariant_, drcScDecomposition_);
    return drcCalc.calculate(jtdResults);
}

double FrtbCalculator::getLgdForSeniority(const std::string& seniority) const {

    const std::map<std::string, double> LGD_MAP = {
        {"EQUITY", 1.0}, {"NON-SENIOR", 1.0}, {"SENIOR", 0.75}, {"COVERED", 0.25}};

    auto it = LGD_MAP.find(seniority);
    if (it == LGD_MAP.end()) {
        QL_FAIL("Unexpected seniority: " + seniority +
                                    ". Expected one of {EQUITY, NON-SENIOR, SENIOR, COVERED}");
    }
    return it->second;
}

std::map<drcBucketKey, double> FrtbCalculator::drcJtdCalculator(
    const BucketedCrifRecords& buckets,
    const QuantLib::Date& aod) const {

    std::map<drcBucketKey, double> drcJtdResults;

    QuantLib::DayCounter dc = QuantLib::ActualActual(QuantLib::ActualActual::ISDA);

    // Process DRC Non-Securitization records
    for (const auto& [key, records] : buckets.drcNonSecRecords) {
        for (const auto& record : records) {
            try {
                // Standard DRC non-securitization calculation
                const double lgd = (record.coveredBondInd == "Y") ? 0.25 : getLgdForSeniority(record.label2);
                const QuantLib::Date& maturityDate = ore::data::parseDate(record.endDate);
                const double timeUntilMaturity = dc.yearFraction(aod, maturityDate);
                const double maturity = std::clamp(timeUntilMaturity, 0.25, 1.0); // MAR 22.15, 22.18
                const double notional = std::stod(record.label3);
                const double pnl = record.amountUsd - notional; // MAR 22.14
                const double amount = (record.longShortInd == "L") ? // 22.11, 22.13
                    std::max(lgd * notional + pnl, 0.0) :
                    std::min(lgd * notional + pnl, 0.0);
                const double jtdAmount = maturity * amount;

                // Determine seniority key based on variant
                std::string seniorityKey = record.label2;
                if (drcNsVariant_ == 2 && record.coveredBondInd == "Y") {
                    // Variant 2: Store covered bonds as separate "COVERED" tier
                    seniorityKey = "COVERED";
                }

                drcJtdResults[{key.riskClass, record.bucket, record.qualifier,
                              record.creditQuality, seniorityKey, "", ""}] += jtdAmount;

            } catch (const std::exception& e) {
                QL_FAIL("Error processing FRTB DRC Non-Sec JTD: " + std::string(e.what()));
            } catch (...) {
                QL_FAIL("Error processing FRTB DRC Non-Sec JTD: unknown error");
            }
        }
    }

    // Process DRC Securitization Non-CTP records
    for (const auto& [key, records] : buckets.drcSecNonCtpRecords) {
        for (const auto& record : records) {
            try {
                // SA-DRC non-CTP securitization calculation - calculate unweighted JTD
                const QuantLib::Date& maturityDate = ore::data::parseDate(record.endDate);
                const double timeUntilMaturity = dc.yearFraction(aod, maturityDate);
                const double maturity = std::clamp(timeUntilMaturity, 0.25, 1.0); // MAR 22.15, 22.18

                // MWJTD = AmountUSD * Maturity (unweighted)
                const double jtdAmount = record.amountUsd * maturity;

                drcJtdResults[{key.riskClass, record.bucket, record.qualifier,
                              record.creditQuality, record.label2, "", record.trancheThickness}] += jtdAmount;

            } catch (const std::exception& e) {
                QL_FAIL("Error processing FRTB DRC Sec Non-CTP JTD: " + std::string(e.what()));
            } catch (...) {
                QL_FAIL("Error processing FRTB DRC Sec Non-CTP JTD: unknown error");
            }
        }
    }

    // Process DRC Securitization CTP records
    for (const auto& [key, records] : buckets.drcSecCtpRecords) {
        for (const auto& record : records) {
            try {
                // CTP securitization calculation - calculate unweighted JTD
                const QuantLib::Date& maturityDate = ore::data::parseDate(record.endDate);
                const double timeUntilMaturity = dc.yearFraction(aod, maturityDate);
                const double maturity = std::clamp(timeUntilMaturity, 0.25, 1.0); // MAR 22.15, 22.18

                // Calculate Size factor based on Label1 (tranche range)
                double size = 1.0; // Default size
                if (!record.label1.empty() && record.label1.find(" - ") != std::string::npos) {
                    try {
                        size_t dashPos = record.label1.find(" - ");
                        std::string startStr = record.label1.substr(0, dashPos);
                        std::string endStr = record.label1.substr(dashPos + 3);
                        int start = std::stoi(startStr);
                        int end = std::stoi(endStr);
                        size = static_cast<double>(end - start + 1);
                    } catch (...) {
                        size = 1.0; // Fallback if parsing fails
                    }
                }

                const double jtdAmount = record.amountUsd * size * maturity;

                // Store JTD with bb_rw (banking book risk weight) from CRIF
                // bb_rw will be stored in the trancheThickness field for now (reusing existing structure)
                drcJtdResults[{key.riskClass, record.bucket, record.qualifier,
                              record.creditQuality, record.label2, record.label1, record.bb_rw}] += jtdAmount;

            } catch (const std::exception& e) {
                QL_FAIL("Error processing FRTB DRC Sec CTP JTD: " + std::string(e.what()));
            } catch (...) {
                QL_FAIL("Error processing FRTB DRC Sec CTP JTD: unknown error");
            }
        }
    }

    return drcJtdResults;
}

FrtbCalculator::IntraBucketResults FrtbCalculator::computeKbSb(const BucketKey& key,
                                                               const std::vector<ore::analytics::CrifRecord>& records) const {
    IntraBucketResults results;
    bool isCurvature = key.capitalRequirement == FrtbParameters::CapitalRequirement::Curvature;
    bool isEquityBucket11 = key.riskClass == FrtbParameters::RiskClass::Equity && key.bucket == "11";
    bool isCreditBucket16 = (key.riskClass == FrtbParameters::RiskClass::CSRNonSec ||
                             key.riskClass == FrtbParameters::RiskClass::CSRCorrCTP) &&
                            key.bucket == "16";
    bool isCreditNonCTPBucket25 = (key.riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT && key.bucket == "25");

    if (((isEquityBucket11 || isCreditBucket16) && !isCurvature) || isCreditNonCTPBucket25) {
        for (auto it = records.begin(); it != records.end(); ++it) {
            results.sb += it->amountUsd;
            double amount = isCurvature ? std::max(it->amountUsd, 0.0) : it->amountUsd;
            results.kb += std::abs(amount);
        }
    } else {
        for (auto it = records.begin(); it != records.end(); ++it) {
            results.sb += it->amountUsd;
            double amount = isCurvature ? std::max(it->amountUsd, 0.0) : it->amountUsd;
            results.kb += std::pow(amount, 2.0);
            auto it2 = it;
            for (++it2; it2 != records.end(); it2++) {
                double psi = isCurvature && it->amountUsd < 0.0 && it2->amountUsd < 0.0 ? 0.0 : 1.0;
                double rho = correlations_->intraBucketCorrelation(key.capitalRequirement, key.riskClass, key.bucket,
                                                                   *it, *it2, key.scenario);
                results.kb += 2 * it->amountUsd * it2->amountUsd * rho * psi;
            }
        }
        results.kb = std::sqrt(std::max(0.0, results.kb));
    }
    return results;
}

std::map<BucketKey, FrtbCalculator::IntraBucketResults>
FrtbCalculator::intraBucket(const BucketedCrifRecords& buckets, FrtbParameters::CorrelationScenario scenario) const {
    std::map<BucketKey, IntraBucketResults> results;
    // Split
    // Non-Curvature risk factors
    for (const auto& [key, records] : buckets.nonCurvatureRecords) {
        if (key.capitalRequirement != FrtbParameters::CapitalRequirement::Curvature) {
            auto result = computeKbSb({scenario, key.riskClass, key.capitalRequirement, key.bucket}, records);
            results[{scenario, key.riskClass, key.capitalRequirement, key.bucket}] = result;
        }
    }
    // Curvature Risk Factors
    for (const auto& [key, records] : buckets.curvatureRecords) {
        if (key.capitalRequirement == FrtbParameters::CapitalRequirement::Curvature) {
            IntraBucketResults result;
            auto result_up = computeKbSb({scenario, key.riskClass, key.capitalRequirement, key.bucket}, records.upShift);
            auto result_down = computeKbSb({scenario, key.riskClass, key.capitalRequirement, key.bucket}, records.downShift);
            result.kb = std::max(result_up.kb, result_down.kb);
            if (result_up.kb > result_down.kb && !QuantLib::close_enough(result_up.kb, result_down.kb)) {
                result.sb = result_up.sb;
            } else if (result_up.kb < result_down.kb && !QuantLib::close_enough(result_up.kb, result_down.kb)) {
                result.sb = result_down.sb;
            } else {
                result.sb = std::max(result_up.sb, result_down.sb);
            }
            results[{scenario, key.riskClass, key.capitalRequirement, key.bucket}] = result;
        }
    }
    return results;
}

std::vector<double> negativeSquareRootSb(const std::vector<double>& Kb, const std::vector<double>& Sb) {
    std::vector<double> SbNegRoot;
    for (size_t i = 0; i < Kb.size(); ++i) {
        double minKS = std::min(Kb[i], Sb[i]);
        SbNegRoot.push_back(std::max(minKS, -Kb[i]));
    }
    return SbNegRoot;
}

double FrtbCalculator::crossBucketAggregation(FrtbParameters::RiskClass riskClass, FrtbParameters::CapitalRequirement capitalReq,
                              const std::vector<std::string>& bucket, const std::vector<double>& Kb,
                              const std::vector<double>& Sb, bool isCurvature,
                              FrtbParameters::CorrelationScenario scenario) const {
    double total = 0.0;
    for (size_t i = 0; i < bucket.size(); ++i) {
        total += std::pow(Kb[i], 2.0);
        for (size_t j = i + 1; j < bucket.size(); ++j) {
            double rho = correlations_->crossBucketCorrelation(capitalReq, riskClass, bucket[i], bucket[j], scenario);
            double psi = (isCurvature && Sb[i] < 0.0 && Sb[j] < 0.0) ? 0.0 : 1.0;
            total += 2.0 * Sb[i] * Sb[j] * rho * psi;
        }
    }
    return total;
}

std::map<BucketKey, double>
FrtbCalculator::crossBucket(const std::map<BucketKey, FrtbCalculator::IntraBucketResults>& intrabucketResults,
                            FrtbParameters::CorrelationScenario scenario) const {
    std::map<BucketKey, double> results;
    for (auto capitalReq : FrtbParameters::capitalRequirements) {
        bool isCurvature = capitalReq == FrtbParameters::CapitalRequirement::Curvature;
        for (auto riskClass : FrtbParameters::riskClasses) {
            bool isCreditRiskNonCorrelationSec = riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT;
            std::vector<std::string> bucket;
            std::vector<double> Kb;
            std::vector<double> Sb;
            for (const auto& [key, intraBucketResult] : intrabucketResults) {
                if (key.riskClass == riskClass && key.capitalRequirement == capitalReq && key.scenario == scenario) {
                    bucket.push_back(key.bucket);
                    Kb.push_back(intraBucketResult.kb);
                    Sb.push_back(intraBucketResult.sb);
                }
            }
            if (bucket.size() > 0) {
                double total = 0.0;
                if (!isCreditRiskNonCorrelationSec) {
                    total = crossBucketAggregation(riskClass, capitalReq, bucket, Kb, Sb, isCurvature, scenario);
                    bool negativeSquareRoot = !isCurvature && total < 0.0;
                    if (negativeSquareRoot) {
                        auto SbAlternative = negativeSquareRootSb(Kb, Sb);
                        total = crossBucketAggregation(riskClass, capitalReq, bucket, Kb, SbAlternative, isCurvature,
                                                       scenario);
                    }
                } else {
                    QuantLib::Real others = 0;
                    for (size_t i = 0; i < bucket.size(); i++) {
                        if (bucket[i] != "25") {
                            total += std::pow(Kb[i], 2.0);
                        } else {
                            others += std::pow(Kb[i], 2.0);
                        }
                    }
                    total = std::sqrt(total) + std::sqrt(others);
                    total = std::pow(total, 2.0);
                }
                total = isCurvature ? std::max(total, 0.0) : total;
                total = std::sqrt(total);
                results[{scenario, riskClass, capitalReq, TOTAL_BUCKET}] = total;
            }
        }
    }
    return results;
}

std::map<BucketKey, double>
FrtbCalculator::sensiBasedCapitalByCapitalRequirement(const std::map<BucketKey, double>& crossBucketResults,
                                                      FrtbParameters::CorrelationScenario scenario) const {
    std::map<BucketKey, double> results;
    for (auto [key, capital] : crossBucketResults) {
        if (key.bucket == TOTAL_BUCKET && key.scenario == scenario) {
            results[{scenario, FrtbParameters::RiskClass::TOTAL, key.capitalRequirement, TOTAL_BUCKET}] += capital;
        }
    }
    return results;
}

std::pair<BucketKey, double>
FrtbCalculator::sensiBasedCapitalByScenario(const std::map<BucketKey, double>& capitalReqResults,
                                            FrtbParameters::CorrelationScenario scenario) const {
    double result = 0.0;
    for (auto [key, capital] : capitalReqResults) {
        if (key.riskClass == FrtbParameters::RiskClass::TOTAL && key.bucket == TOTAL_BUCKET && key.scenario == scenario) {
            result += capital;
        }
    }
    BucketKey key = {scenario, FrtbParameters::RiskClass::TOTAL, FrtbParameters::CapitalRequirement::TOTAL, TOTAL_BUCKET};
    return std::make_pair(key, result);
}

void FrtbSensiBasedCapitalResults::writeReport(QuantLib::ext::shared_ptr<ore::data::Report> reportFrtb) const {
    reportFrtb->addColumn("CorrelationScenario", string())
        .addColumn("CapitalRequirement", string())
        .addColumn("RiskClass", string())
        .addColumn("Bucket", string())
        .addColumn("FrtbCharge", double(), 2);

    for (const auto& [key, capital] : results_) {
        reportFrtb->next();
        reportFrtb->add(ore::data::to_string(key.scenario))
            .add(ore::data::to_string(key.capitalRequirement))
            .add(ore::data::to_string(key.riskClass))
            .add(key.bucket)
            .add(capital);
    }
    reportFrtb->end();
}

void FrtbRraoCapitalResults::writeReport(QuantLib::ext::shared_ptr<ore::data::Report> reportFrtbRrao) const {
    reportFrtbRrao->addColumn("CorrelationScenario", string())
        .addColumn("CapitalRequirement", string())
        .addColumn("RiskClass", string())
        .addColumn("Bucket", string())
        .addColumn("FrtbCharge", double(), 2);

    for (const auto& [key, capital] : rraoResults_) {
        reportFrtbRrao->next();
        reportFrtbRrao->add(ore::data::to_string(key.scenario))
            .add(ore::data::to_string(key.capitalRequirement))
            .add(ore::data::to_string(key.riskClass))
            .add(TOTAL_BUCKET)
            .add(capital);
    }
    reportFrtbRrao->end();
}

void FrtbDrcCapitalResults::writeReport(QuantLib::ext::shared_ptr<ore::data::Report> reportFrtbDrc) const {
    reportFrtbDrc->addColumn("CorrelationScenario", string())
        .addColumn("CapitalRequirement", string())
        .addColumn("RiskClass", string())
        .addColumn("Bucket", string())
        .addColumn("FrtbCharge", double(), 2);

    for (const auto& [key, capital] : drcResults_) {
        reportFrtbDrc->next();
        reportFrtbDrc->add(ore::data::to_string(key.scenario))
            .add(ore::data::to_string(key.capitalRequirement))
            .add(ore::data::to_string(key.riskClass))
            .add(key.bucket)
            .add(capital);
    }
    reportFrtbDrc->end();
}

} // namespace analytics
} // namespace oreplus

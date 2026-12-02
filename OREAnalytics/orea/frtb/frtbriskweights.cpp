#include <map>
#include <orea/frtb//frtbriskweights.hpp>
#include <ql/errors.hpp>
#include <set>

namespace ore {
namespace analytics {

const double FrtbRiskWeights::fxRiskWeight_ = 0.15;

FrtbRiskWeights::FrtbRiskWeights(const std::string& baseCurrency, RegulationParameters regulationParameters,
                                 bool applyMAR21_44, bool applyMAR21_88)
    : baseCurrency_(baseCurrency), regulationParameters_(regulationParameters),
      applyMAR21_44_(applyMAR21_44), applyMAR21_88_(applyMAR21_88) {

    // Initialise GIRR risk weights (MAR 21.44)
    weights_[FrtbParameters::RiskClass::GIRR] = {{"0.25", 0.017},
                                                  {"0.5", 0.017},
                                                  {"1", 0.016},
                                                  {"2", 0.013},
                                                  {"3", 0.012},
                                                  {"5", 0.011},
                                                  {"10", 0.011},
                                                  {"15", 0.011},
                                                  {"20", 0.011},
                                                  {"30", 0.011}};

    // Initialise Equity risk weights (MAR 21.77)
    weights_[FrtbParameters::RiskClass::Equity] = {{"1", 0.55},
                                                    {"2", 0.60},
                                                    {"3", 0.45},
                                                    {"4", 0.55},
                                                    {"5", 0.30},
                                                    {"6", 0.35},
                                                    {"7", 0.40},
                                                    {"8", 0.50},
                                                    {"9", 0.70},
                                                    {"10", 0.50},
                                                    {"11", 0.70},
                                                    {"12", 0.15},
                                                    {"13", 0.25}};

    // Initialise Commodity risk weights (MAR 21.82)
    weights_[FrtbParameters::RiskClass::Commodity] = {{"1", 0.30},
                                                       {"2", 0.35},
                                                       {"3", 0.60},
                                                       {"4", 0.80},
                                                       {"5", 0.40},
                                                       {"6", 0.45},
                                                       {"7", 0.20},
                                                       {"8", 0.35},
                                                       {"9", 0.25},
                                                       {"10", 0.35},
                                                       {"11", 0.50}};

    // Initialise CSR risk weights based on regulation
    if (regulationParameters_ == RegulationParameters::BCBS) {
        // CSR Non-Securitization (MAR 21.53) - BCBS framework with 18 buckets
        weights_[FrtbParameters::RiskClass::CSRNonSec] = {{"1", 0.005},
                                                           {"2", 0.01},
                                                           {"3", 0.05},
                                                           {"4", 0.03},
                                                           {"5", 0.03},
                                                           {"6", 0.02},
                                                           {"7", 0.015},
                                                           {"8", 0.025},
                                                           {"9", 0.02},
                                                           {"10", 0.04},
                                                           {"11", 0.12},
                                                           {"12", 0.07},
                                                           {"13", 0.085},
                                                           {"14", 0.055},
                                                           {"15", 0.05},
                                                           {"16", 0.12},
                                                           {"17", 0.015},
                                                           {"18", 0.05}};

        // CSR Correlation Trading Portfolio (MAR 21.59) - BCBS framework with 16 buckets
        weights_[FrtbParameters::RiskClass::CSRCorrCTP] = {{"1", 0.04},
                                                            {"2", 0.04},
                                                            {"3", 0.08},
                                                            {"4", 0.05},
                                                            {"5", 0.04},
                                                            {"6", 0.03},
                                                            {"7", 0.02},
                                                            {"8", 0.06},
                                                            {"9", 0.13},
                                                            {"10", 0.13},
                                                            {"11", 0.16},
                                                            {"12", 0.10},
                                                            {"13", 0.12},
                                                            {"14", 0.12},
                                                            {"15", 0.12},
                                                            {"16", 0.13}};
    } else if (regulationParameters_ == RegulationParameters::CRR2) {
        // CSR Non-Securitization (Article 325ah Table 4) - CRR2 framework with 20 buckets
        // Note: Bucket 10 set to 2.5% (conservative approach)
        weights_[FrtbParameters::RiskClass::CSRNonSec] = {{"1", 0.005},
                                                           {"2", 0.005},
                                                           {"3", 0.01},
                                                           {"4", 0.05},
                                                           {"5", 0.03},
                                                           {"6", 0.03},
                                                           {"7", 0.02},
                                                           {"8", 0.015},
                                                           {"9", 0.01},
                                                           {"10", 0.025},
                                                           {"11", 0.02},
                                                           {"12", 0.04},
                                                           {"13", 0.12},
                                                           {"14", 0.07},
                                                           {"15", 0.085},
                                                           {"16", 0.055},
                                                           {"17", 0.05},
                                                           {"18", 0.12},
                                                           {"19", 0.015},
                                                           {"20", 0.05}};

        // CSR Correlation Trading Portfolio (Article 325ak) - CRR2 framework with 18 buckets
        weights_[FrtbParameters::RiskClass::CSRCorrCTP] = {{"1", 0.04},
                                                            {"2", 0.04},
                                                            {"3", 0.04},
                                                            {"4", 0.08},
                                                            {"5", 0.05},
                                                            {"6", 0.04},
                                                            {"7", 0.03},
                                                            {"8", 0.02},
                                                            {"9", 0.03},
                                                            {"10", 0.06},
                                                            {"11", 0.13},
                                                            {"12", 0.13},
                                                            {"13", 0.16},
                                                            {"14", 0.10},
                                                            {"15", 0.12},
                                                            {"16", 0.12},
                                                            {"17", 0.12},
                                                            {"18", 0.13}};
    }

    // Initialize CSR Non-Correlation Trading Portfolio risk weights (MAR 21.62)
    weights_[FrtbParameters::RiskClass::CSRNonCorrNonCRT] = {{"1", 0.009},
                                                              {"2", 0.015},
                                                              {"3", 0.02},
                                                              {"4", 0.02},
                                                              {"5", 0.008},
                                                              {"6", 0.012},
                                                              {"7", 0.012},
                                                              {"8", 0.014},
                                                              {"9", 0.01125},
                                                              {"10", 0.01875},
                                                              {"11", 0.025},
                                                              {"12", 0.025},
                                                              {"13", 0.01},
                                                              {"14", 0.015},
                                                              {"15", 0.015},
                                                              {"16", 0.0175},
                                                              {"17", 0.01575},
                                                              {"18", 0.02625},
                                                              {"19", 0.035},
                                                              {"20", 0.035},
                                                              {"21", 0.014},
                                                              {"22", 0.021},
                                                              {"23", 0.021},
                                                              {"24", 0.0245},
                                                              {"25", 0.035}};
}

double FrtbRiskWeights::riskWeight(FrtbParameters::CapitalRequirement capReq, FrtbParameters::RiskClass riskClass,
                                   const ore::analytics::CrifRecord& record) const {
    if (capReq == FrtbParameters::CapitalRequirement::Delta) {
        switch (riskClass) {
        case FrtbParameters::RiskClass::GIRR:
            return girrDeltaRiskWeight(record.qualifier, record.label1);
        case FrtbParameters::RiskClass::FX:
            return fxDeltaRiskWeight(record.qualifier);
        case FrtbParameters::RiskClass::Equity:
            return equityDeltaRiskWeight(record.bucket, record.label2);
        case FrtbParameters::RiskClass::Commodity:
            return commodityDeltaRiskWeight(record.bucket);
        case FrtbParameters::RiskClass::CSRNonSec:
            return creditNonSecRiskWeight(record.bucket, record.label2, record.creditQuality);
        case FrtbParameters::RiskClass::CSRCorrCTP:
            return creditCorrCTPRiskWeight(record.bucket, record.label2, record.creditQuality);
        case FrtbParameters::RiskClass::CSRNonCorrNonCRT:
            return creditSecNonCTPRiskWeight(record.bucket);
        default:
            QL_FAIL("risk weight: Unhandled risk class " << riskClass);
        }
    } else if (capReq == FrtbParameters::CapitalRequirement::Vega && riskClass == FrtbParameters::RiskClass::Equity) {
        return equityVegaRiskWeight(record.bucket);
    } else if (riskClass == FrtbParameters::RiskClass::DRCNonSec) {
        return drcNonSecRiskWeight(record.creditQuality);
    } else if (riskClass == FrtbParameters::RiskClass::CSRNonCorrNonCRT && capReq == FrtbParameters::CapitalRequirement::DRC) {
        return 1.0; // Risk weight will be applied in the DRC calculation, not here
    } else if (riskClass == FrtbParameters::RiskClass::DRCSecCTP) {
        return 1.0; // Risk weight will be applied in the DRC calculation, not here
    } else if (riskClass == FrtbParameters::RiskClass::RRAO_1_PERCENT) {
        return 0.01;
    } else if (riskClass == FrtbParameters::RiskClass::RRAO_01_PERCENT) {
        return 0.001;
    } else {
        return 1.0;
    }
}

double FrtbRiskWeights::maxRiskWeight(const FrtbParameters::RiskClass riskClass) const {
    if (riskClass == FrtbParameters::RiskClass::FX) {
        return fxRiskWeight_;
    } else {
        auto it = weights_.find(riskClass);
        QL_REQUIRE(it != weights_.end(), "No risk weights found for risk class" << riskClass);
        const auto& weights = it->second;
        auto maxElement = std::max_element(weights.begin(), weights.end(), [](const auto& w1, const auto& w2) -> bool {
            return w1.second < w2.second;
        });
        return maxElement->second;
    }
}

double FrtbRiskWeights::girrDeltaRiskWeight(const std::string& currency, const std::string& tenor) const {
    // MAR 21.44: Basel specified currencies, plus the domestic reporting currency
    static const std::set<std::string> girrSqrt2Currencies = {"EUR", "USD", "GBP", "AUD", "JPY", "SEK", "CAD"};
    double factor = 1.0;
    if (applyMAR21_44_ && (girrSqrt2Currencies.count(currency) > 0 || currency == baseCurrency_)) {
        factor = std::sqrt(2.0);
    }
    if (tenor == "INFL" || tenor == "XCCY") {
        // MAR 21.43
        return 0.016 / factor;
    } else {
        // MAR 21.42
        return getRiskWeight(FrtbParameters::RiskClass::GIRR, tenor) / factor;
    }
}

double FrtbRiskWeights::fxDeltaRiskWeight(const std::string& currency) const {
    // CRR2 Article 325av: ERM II currencies with reduced risk weights
    // These take precedence over MAR 21.88 liquid currency adjustments
    if (regulationParameters_ == RegulationParameters::CRR2) {
        if (currency == "DKK") return 0.0225;  // Article 325av(2): Danish Krone (±2.25% fluctuation band)
        if (currency == "BGN") return 0.05;    // Article 325av(3): Bulgarian Lev (±15% fluctuation band)
        if (currency == "NRL") return 0.075;   // Article 325av(5): Imaginary CCY used by ISDA (±15% fluctuation band)
    }

    // MAR 21.88: Standard FX risk weight with liquid currency adjustment
    double divisor = 1;
    static std::set<std::string> fxWeightCurrenciesMAR21_88 = {"USD", "EUR", "JPY", "GBP", "AUD", "CAD", "CHF",
                                                               "MXN", "CNY", "NZD", "RUB", "HKD", "SGD", "TRY",
                                                               "KRW", "SEK", "ZAR", "INR", "NOK", "BRL"};
    if (applyMAR21_88_ && fxWeightCurrenciesMAR21_88.count(currency) > 0 && fxWeightCurrenciesMAR21_88.count(baseCurrency_) > 0) {
        divisor = std::sqrt(2.0);
    }
    return fxRiskWeight_ / divisor;
}

double FrtbRiskWeights::equityDeltaRiskWeight(const std::string& bucket, const std::string& spotRepoFlag) const {
    auto rw = getRiskWeight(FrtbParameters::RiskClass::Equity, bucket);
    if (spotRepoFlag == "SPOT")
        return rw;
    else if (spotRepoFlag == "REPO") // if it is REPO
        return rw / 100;
    else
        QL_FAIL("Unexpected SpotRepoFlag '" << spotRepoFlag << ", expect SPOT or REPO");
}

double FrtbRiskWeights::commodityDeltaRiskWeight(const std::string bucket) const {
    return getRiskWeight(FrtbParameters::RiskClass::Commodity, bucket);
}

double FrtbRiskWeights::creditNonSecRiskWeight(const std::string& bucket, const std::string bondCdsFlag,
                                               const std::string creditQuality) const {
    return mar21_52rule(true, bucket, bondCdsFlag, creditQuality);
}

double FrtbRiskWeights::creditCorrCTPRiskWeight(const std::string& bucket, const std::string bondCdsFlag,
                                                const std::string creditQuality) const {
    return mar21_52rule(false, bucket, bondCdsFlag, creditQuality);
}

double FrtbRiskWeights::creditSecNonCTPRiskWeight(const std::string& bucket) const {
    return getRiskWeight(FrtbParameters::RiskClass::CSRNonCorrNonCRT, bucket);
}

double FrtbRiskWeights::equityVegaRiskWeight(const std::string& bucket) const {
    static std::set<std::string> EquitySmallCapBucketLabels = {"9", "10", "11"};
    if (std::find(EquitySmallCapBucketLabels.begin(), EquitySmallCapBucketLabels.end(), bucket) !=
        EquitySmallCapBucketLabels.end())
        return 1.;
    else
        return (0.55 * std::sqrt(20.0)) / std::sqrt(10.0); // 21.92
}

double FrtbRiskWeights::drcNonSecRiskWeight(const std::string& creditQuality) const {
    // MAR 22.24
    static const std::map<std::string, double> creditQualityRiskWeight = {
        {"AAA", 0.005}, {"AA", 0.02}, {"A", 0.03}, {"BBB", 0.06},     {"BB", 0.15},        {"B", 0.30},
        {"CCC", 0.50},  {"CC", 0.50}, {"C", 0.50}, {"UNRATED", 0.15}, {"DEFAULTED", 1.00}, {"ZERO_RW", 0.00}};

    auto it = creditQualityRiskWeight.find(creditQuality);
    QL_REQUIRE(it != creditQualityRiskWeight.end(),
               "No risk weight found for credit quality: " << creditQuality);
    return it->second;
}

double FrtbRiskWeights::drcCreditQualityRiskWeight(const std::string& creditQuality) const {
    return drcNonSecRiskWeight(creditQuality);
}

double FrtbRiskWeights::drcSecNonCtpRiskWeight(const std::string& seniority, const std::string& creditQuality) const {
    // MAR 22.24 - Securitization risk weight by seniority and credit quality
    // Maps credit quality + seniority to appropriate risk weight
    static const std::map<std::string, std::pair<double, double>> riskWeightTable = {
        // {creditQuality, {seniorRW, nonSeniorRW}}
        {"AAA", {0.012, 0.012}},
        {"AA+", {0.012, 0.012}},
        {"AA", {0.02, 0.024}},
        {"AA-", {0.024, 0.032}},
        {"A+", {0.032, 0.048}},
        {"A", {0.04, 0.064}},
        {"A-", {0.048, 0.096}},
        {"BBB+", {0.06, 0.136}},
        {"BBB", {0.072, 0.176}},
        {"BBB-", {0.096, 0.264}},
        {"BB+", {0.112, 0.376}},
        {"BB", {0.128, 0.496}},
        {"BB-", {0.16, 0.6}},
        {"B+", {0.2, 0.72}},
        {"B", {0.248, 0.84}},
        {"B-", {0.304, 0.904}},
        {"CCC+", {0.368, 1.0}},
        {"CCC", {0.368, 1.0}},
        {"CCC-", {0.368, 1.0}},
        {"D", {1.0, 1.0}},
        {"UNRATED", {1.0, 1.0}}
    };

    bool isSenior = (seniority == "SENIOR");
    auto it = riskWeightTable.find(creditQuality);
    if (it != riskWeightTable.end()) {
        return isSenior ? it->second.first : it->second.second;
    }
    return 1.0;
}

double FrtbRiskWeights::mar21_52rule(bool isNonSecuritization, const std::string& bucket, const std::string bondCdsFlag,
                                     const std::string creditQuality) const {
    // MAR 21.52 special rule for bucket 8 covered bonds (BCBS only)
    // In CRR2, bucket 8 is healthcare/utilities, covered bonds are buckets 9-10
    static std::set<std::string> creditQualityLabelsMAR21_52 = {"AA-", "AA", "AA+", "AAA-", "AAA", "AAA+"};
    if (regulationParameters_ == RegulationParameters::BCBS && bucket == "8" && bondCdsFlag == "BOND" &&
        creditQualityLabelsMAR21_52.count(creditQuality) == 1) {
        return 0.015;
    }
    auto riskClass = isNonSecuritization ? FrtbParameters::RiskClass::CSRNonSec : FrtbParameters::RiskClass::CSRCorrCTP;
    auto rw = getRiskWeight(riskClass, bucket);
    return rw;
}

double FrtbRiskWeights::getRiskWeight(FrtbParameters::RiskClass riskClass, const std::string& bucket) const {
    // Additional validation for CSRCorrCTP under BCBS
    if (riskClass == FrtbParameters::RiskClass::CSRCorrCTP && regulationParameters_ == RegulationParameters::BCBS) {
        if (bucket == "17" || bucket == "18") {
            QL_FAIL("Buckets 17 and 18 are not valid under BCBS regulation for CSRCorrCTP. "
                    "Use CRR2 regulation to access these buckets.");
        }
    }

    // Additional validation for CSRNonSec under BCBS
    if (riskClass == FrtbParameters::RiskClass::CSRNonSec && regulationParameters_ == RegulationParameters::BCBS) {
        if (bucket == "19" || bucket == "20") {
            QL_FAIL("Buckets 19 and 20 are not valid under BCBS regulation for CSRNonSec. "
                    "Use CRR2 regulation to access these buckets.");
        }
    }

    auto it = weights_.find(riskClass);
    QL_REQUIRE(it != weights_.end(), "No weights found for risk class " << riskClass);
    auto rw = it->second.find(bucket);
    QL_REQUIRE(rw != it->second.end(), "No weights found for risk class " << riskClass << " and bucket " << bucket);
    return rw->second;
}

double FrtbRiskWeights::drcSecNonCTPRiskWeight(const ore::analytics::CrifRecord& record, const QuantLib::Date& aod) const {
    // SA-DRC non-CTP calculation based on MAR 22.25-22.28
    static const std::map<std::string, std::map<std::string, double>> ratingMap = {
        {"SENIOR", {
            {"AAA", 0.012}, {"AA+", 0.012}, {"AA", 0.02}, {"AA-", 0.024},
            {"A+", 0.032}, {"A", 0.04}, {"A-", 0.048}, {"BBB+", 0.06},
            {"BBB", 0.072}, {"BBB-", 0.096}, {"BB+", 0.112}, {"BB", 0.128},
            {"BB-", 0.16}, {"B+", 0.2}, {"B", 0.248}, {"B-", 0.304},
            {"CCC+", 0.368}, {"CCC", 0.368}, {"CCC-", 0.368},
            {"D", 1.0}, {"UNRATED", 1.0}
        }},
        {"NON-SENIOR", {
            {"AAA", 0.012}, {"AA+", 0.012}, {"AA", 0.024}, {"AA-", 0.032},
            {"A+", 0.048}, {"A", 0.064}, {"A-", 0.096}, {"BBB+", 0.136},
            {"BBB", 0.176}, {"BBB-", 0.264}, {"BB+", 0.376}, {"BB", 0.496},
            {"BB-", 0.6}, {"B+", 0.72}, {"B", 0.84}, {"B-", 0.904},
            {"CCC+", 1.0}, {"CCC", 1.0}, {"CCC-", 1.0},
            {"D", 1.0}, {"UNRATED", 1.0}
        }}
    };

    // Component 1: Fixed supervisory haircut
    double component1 = 0.15 * 0.08; // 1.2% as per regulations

    // Component 2: Seniority-based risk weight adjusted for tranche thickness
    double component2 = 0.0;
    auto seniorityIt = ratingMap.find(record.label2);
    if (seniorityIt != ratingMap.end()) {
        auto ratingIt = seniorityIt->second.find(record.creditQuality);
        if (ratingIt != seniorityIt->second.end()) {
            double rw = ratingIt->second;
            // Adjust for tranche thickness if available
            double trancheThickness = 0.0;
            if (!record.trancheThickness.empty()) {
                try {
                    trancheThickness = std::stod(record.trancheThickness);
                } catch (...) {
                    trancheThickness = 0.0;
                }
            }
            component2 = rw * (1.0 - std::min(trancheThickness, 0.5));
        }
    }

    // Component 3: Senior risk weight for the same credit quality
    double component3 = 0.0;
    auto seniorRatingIt = ratingMap.at("SENIOR").find(record.creditQuality);
    if (seniorRatingIt != ratingMap.at("SENIOR").end()) {
        component3 = seniorRatingIt->second;
    }

    // Return the maximum of the three components
    return std::max({component1, component2, component3});
}

} // namespace analytics
} // namespace oreplus

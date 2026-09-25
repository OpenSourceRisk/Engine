/*
 Copyright (C) 2016-2021 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/dateparsers.hpp>

#include <ql/errors.hpp>

#include <boost/algorithm/string.hpp>

#include <map>

using boost::iequals;

using namespace QuantLib;
using namespace QuantExt;
using namespace std;
using CQF = CommodityQuantityFrequency;

namespace QuantExt {

ostream& operator<<(ostream& os, CommodityQuantityFrequency cqf) {
    if (cqf == CQF::PerCalculationPeriod) {
        return os << "PerCalculationPeriod";
    } else if (cqf == CQF::PerCalendarDay) {
        return os << "PerCalendarDay";
    } else if (cqf == CQF::PerPricingDay) {
        return os << "PerPricingDay";
    } else if (cqf == CQF::PerHour) {
        return os << "PerHour";
    } else if (cqf == CQF::PerHourAndCalendarDay) {
        return os << "PerHourAndCalendarDay";
    } else {
        QL_FAIL("Do not recognise CommodityQuantityFrequency " << static_cast<int>(cqf));
    }
}
}

namespace ore {
namespace data {

PaymentLag parsePaymentLag(const string& s) {
    Period p;
    Integer n;
    if (tryParse<Period>(s, p, parsePeriod))
        return p;
    else if (tryParse<Integer>(s, n, parseInteger))
        return n;
    else
        return 0;
}


AmortizationType parseAmortizationType(const std::string& s) {
    static map<string, AmortizationType> type = {
        {"None", AmortizationType::None},
        {"FixedAmount", AmortizationType::FixedAmount},
        {"RelativeToInitialNotional", AmortizationType::RelativeToInitialNotional},
        {"RelativeToPreviousNotional", AmortizationType::RelativeToPreviousNotional},
        {"Annuity", AmortizationType::Annuity},
        {"LinearToMaturity", AmortizationType::LinearToMaturity}};

    auto it = type.find(s);
    if (it != type.end()) {
        return it->second;
    } else {
        QL_FAIL("Amortitazion type \"" << s << "\" not recognized");
    }
}


QuantLib::CPI::InterpolationType parseObservationInterpolation(const std::string& s) {
    static map<string, CPI::InterpolationType> seq = {
        {"Flat", CPI::Flat}, {"Linear", CPI::Linear}, {"AsIndex", CPI::AsIndex}};
    auto it = seq.find(s);
    if (it != seq.end())
        return it->second;
    else
        QL_FAIL("observation interpolation type \"" << s << "\" not recognised");
}


QuantLib::RateAveraging::Type parseOvernightIndexFutureNettingType(const std::string& s) {
    if (s == "Averaging") {
        return QuantLib::RateAveraging::Type::Simple;
    } else if (s == "Compounding") {
        return QuantLib::RateAveraging::Type::Compound;
    } else {
        QL_FAIL("Overnight Index Future Netting Type '" << s << "' not known, expected 'Averaging' or 'Compounding'");
    }
}

std::ostream& operator<<(std::ostream& os, QuantLib::RateAveraging::Type t) {
    if (t == QuantLib::RateAveraging::Type::Simple)
        return os << "Averaging";
    else if (t == QuantLib::RateAveraging::Type::Compound)
        return os << "Compounding";
    else {
        QL_FAIL("Internal error: unknown RateAveraging::Type - check implementation of operator<< "
                "for this enum");
    }
}

FutureConvention::DateGenerationRule parseFutureDateGenerationRule(const std::string& s) {
    if (s == "IMM")
        return FutureConvention::DateGenerationRule::IMM;
    else if (s == "FirstDayOfMonth")
        return FutureConvention::DateGenerationRule::FirstDayOfMonth;
    else if (s == "IMMAUD" || s == "SecondThursday")  // SecondThursday is a backward-compatible alias for IMMAUD
        return FutureConvention::DateGenerationRule::IMMAUD;
    else if (s == "IMMNZD")
        return FutureConvention::DateGenerationRule::IMMNZD;
    else if (s == "IMMCAD")
        return FutureConvention::DateGenerationRule::IMMCAD;
    else if (s == "IMMEUR")
        return FutureConvention::DateGenerationRule::IMMEUR;
    else {
        QL_FAIL("FutureConvention /  DateGenerationRule '" << s << "' not known, expect 'IMM', 'FirstDayOfMonth',"
                " 'IMMAUD' (alias 'SecondThursday'), 'IMMNZD', 'IMMCAD', or 'IMMEUR'");
    }
}

std::ostream& operator<<(std::ostream& os, FutureConvention::DateGenerationRule t) {
    if (t == FutureConvention::DateGenerationRule::IMM)
        return os << "IMM";
    else if (t == FutureConvention::DateGenerationRule::FirstDayOfMonth)
        return os << "FirstDayOfMonth";
    else if (t == FutureConvention::DateGenerationRule::IMMAUD)
        return os << "IMMAUD";
    else if (t == FutureConvention::DateGenerationRule::IMMNZD)
        return os << "IMMNZD";
    else if (t == FutureConvention::DateGenerationRule::IMMCAD)
        return os << "IMMCAD";
    else if (t == FutureConvention::DateGenerationRule::IMMEUR)
        return os << "IMMEUR";
    else {
        QL_FAIL("Internal error: unknown FutureConvention::DateGenerationRule - check implementation of operator<< "
                "for this enum");
    }
}

FutureConvention::MmFutureDate parseMmFutureDate(const std::string& s) {
    if (s == "IndexMaturity")
        return FutureConvention::MmFutureDate::IndexMaturity;
    else if (s == "NextFutureDate")
        return FutureConvention::MmFutureDate::NextFutureDate;
    else {
        QL_FAIL("FutureConvention / MM future date '" << s
            << "' not known, expect 'IndexMaturity' or 'NextFutureDate'");
    }
}

std::ostream& operator<<(std::ostream& os, FutureConvention::MmFutureDate t) {
    if (t == FutureConvention::MmFutureDate::IndexMaturity)
        return os << "IndexMaturity";
    else if (t == FutureConvention::MmFutureDate::NextFutureDate)
        return os << "NextFutureDate";
    else {
        QL_FAIL("Internal error: unknown FutureConvention::MmFutureDate - check implementation of operator<< "
            "for this enum");
    }
}

InflationSwapConvention::PublicationRoll parseInflationSwapPublicationRoll(const string& s) {
    using IPR = InflationSwapConvention::PublicationRoll;
    if (s == "None") {
        return IPR::None;
    } else if (s == "OnPublicationDate") {
        return IPR::OnPublicationDate;
    } else if (s == "AfterPublicationDate") {
        return IPR::AfterPublicationDate;
    } else {
        QL_FAIL("InflationSwapConvention::PublicationRoll '"
                << s << "' not known, expect "
                << "'None', 'OnPublicationDate' or 'AfterPublicationDate'");
    }
}


ostream& operator<<(ostream& os, InflationSwapConvention::PublicationRoll pr) {
    using IPR = InflationSwapConvention::PublicationRoll;
    if (pr == IPR::None) {
        return os << "None";
    } else if (pr == IPR::OnPublicationDate) {
        return os << "OnPublicationDate";
    } else if (pr == IPR::AfterPublicationDate) {
        return os << "AfterPublicationDate";
    } else {
        QL_FAIL("Unknown InflationSwapConvention::PublicationRoll.");
    }
}


using ADCP = CommodityFutureConvention::AveragingData::CalculationPeriod;
ADCP parseAveragingDataPeriod(const string& s) {
    if (s == "PreviousMonth") {
        return ADCP::PreviousMonth;
    } else if (s == "ExpiryToExpiry") {
        return ADCP::ExpiryToExpiry;
    } else {
        QL_FAIL("AveragingData::CalculationPeriod '" << s << "' not known, expect "
                                                     << "'PreviousMonth' or 'ExpiryToExpiry'");
    }
}

ostream& operator<<(ostream& os, ADCP cp) {
    if (cp == ADCP::PreviousMonth) {
        return os << "PreviousMonth";
    } else if (cp == ADCP::ExpiryToExpiry) {
        return os << "ExpiryToExpiry";
    } else {
        QL_FAIL("Unknown AveragingData::CalculationPeriod.");
    }
}

using PST = PriceSegment::Type;
PriceSegment::Type parsePriceSegmentType(const string& s) {
    if (s == "Future") {
        return PST::Future;
    } else if (s == "AveragingFuture") {
        return PST::AveragingFuture;
    } else if (s == "AveragingSpot") {
        return PST::AveragingSpot;
    } else if (s == "AveragingOffPeakPower") {
        return PST::AveragingOffPeakPower;
    } else if (s == "OffPeakPowerDaily") {
        return PST::OffPeakPowerDaily;
    } else {
        QL_FAIL("PriceSegment::Type '" << s << "' not known, expect "
                                       << "'Future', 'AveragingFuture' or 'AveragingSpot'");
    }
}

ostream& operator<<(ostream& os, PriceSegment::Type pst) {
    if (pst == PST::Future) {
        return os << "Future";
    } else if (pst == PST::AveragingFuture) {
        return os << "AveragingFuture";
    } else if (pst == PST::AveragingSpot) {
        return os << "AveragingSpot";
    } else if (pst == PST::AveragingOffPeakPower) {
        return os << "AveragingOffPeakPower";
    } else if (pst == PST::OffPeakPowerDaily) {
        return os << "OffPeakPowerDaily";
    } else {
        QL_FAIL("Unknown PriceSegment::Type.");
    }
}

CommodityQuantityFrequency parseCommodityQuantityFrequency(const string& s) {
    if (iequals(s, "PerCalculationPeriod")) {
        return CQF::PerCalculationPeriod;
    } else if (iequals(s, "PerCalendarDay")) {
        return CQF::PerCalendarDay;
    } else if (iequals(s, "PerPricingDay")) {
        return CQF::PerPricingDay;
    } else if (iequals(s, "PerHour")) {
        return CQF::PerHour;
    } else if (iequals(s, "PerHourAndCalendarDay")) {
        return CQF::PerHourAndCalendarDay;
    } else {
        QL_FAIL("Could not parse " << s << " to CommodityQuantityFrequency");
    }
}

MomentType parseMomentType(const std::string& s) {
    static map<string, MomentType> momentTypes = {
        {"Variance", MomentType::Variance},
        {"Volatility", MomentType::Volatility},
    };
    auto it = momentTypes.find(s);
    if (it != momentTypes.end()) {
        return it->second;
    } else {
        QL_FAIL("momentTypes \"" << s << "\" not recognized");
    }
}

CreditPortfolioSensitivityDecomposition parseCreditPortfolioSensitivityDecomposition(const std::string& s) {
    if (s == "Underlying") {
        return CreditPortfolioSensitivityDecomposition::Underlying;
    } else if (s == "NotionalWeighted") {
        return CreditPortfolioSensitivityDecomposition::NotionalWeighted;
    } else if (s == "LossWeighted") {
        return CreditPortfolioSensitivityDecomposition::LossWeighted;
    } else if (s == "DeltaWeighted") {
        return CreditPortfolioSensitivityDecomposition::DeltaWeighted;
    } else {
        QL_FAIL("CreditPortfolioSensitivityDecomposition '"
                << s << "' invalid, expected Underlying, NotionalWeighted, LossWeighted, DeltaWeighted");
    }
}

std::ostream& operator<<(std::ostream& os, const CreditPortfolioSensitivityDecomposition d) {
    if (d == CreditPortfolioSensitivityDecomposition::Underlying) {
        return os << "Underlying";
    } else if (d == CreditPortfolioSensitivityDecomposition::NotionalWeighted) {
        return os << "NotionalWeighted";
    } else if (d == CreditPortfolioSensitivityDecomposition::LossWeighted) {
        return os << "LossWeighted";
    } else if (d == CreditPortfolioSensitivityDecomposition::DeltaWeighted) {
        return os << "DeltaWeighted";
    } else {
        QL_FAIL("Unknonw CreditPortfolioSensitivitiyDecomposition value " << static_cast<std::size_t>(d));
    }
}

YieldCurveSegment::Type parseYieldCurveSegment(const string& s) {
    if (iequals(s, "Zero"))
        return YieldCurveSegment::Type::Zero;
    else if (iequals(s, "Zero Spread"))
        return YieldCurveSegment::Type::ZeroSpread;
    else if (iequals(s, "Discount"))
        return YieldCurveSegment::Type::Discount;
    else if (iequals(s, "Deposit"))
        return YieldCurveSegment::Type::Deposit;
    else if (iequals(s, "FRA"))
        return YieldCurveSegment::Type::FRA;
    else if (iequals(s, "Future"))
        return YieldCurveSegment::Type::Future;
    else if (iequals(s, "OIS"))
        return YieldCurveSegment::Type::OIS;
    else if (iequals(s, "Swap"))
        return YieldCurveSegment::Type::Swap;
    else if (iequals(s, "Average OIS"))
        return YieldCurveSegment::Type::AverageOIS;
    else if (iequals(s, "Tenor Basis Swap"))
        return YieldCurveSegment::Type::TenorBasis;
    else if (iequals(s, "Tenor Basis Two Swaps"))
        return YieldCurveSegment::Type::TenorBasisTwo;
    else if (iequals(s, "BMA Basis Swap"))
        return YieldCurveSegment::Type::BMABasis;
    else if (iequals(s, "FX Forward"))
        return YieldCurveSegment::Type::FXForward;
    else if (iequals(s, "Cross Currency Basis Swap"))
        return YieldCurveSegment::Type::CrossCcyBasis;
    else if (iequals(s, "Cross Currency Fix Float Swap"))
        return YieldCurveSegment::Type::CrossCcyFixFloat;
    else if (iequals(s, "Discount Ratio"))
        return YieldCurveSegment::Type::DiscountRatio;
    else if (iequals(s, "FittedBond"))
        return YieldCurveSegment::Type::FittedBond;
    else if (iequals(s, "Yield Plus Default"))
        return YieldCurveSegment::Type::YieldPlusDefault;
    else if (iequals(s, "Weighted Average"))
        return YieldCurveSegment::Type::WeightedAverage;
    else if (iequals(s, "Ibor Fallback"))
        return YieldCurveSegment::Type::IborFallback;
    else if (iequals(s, "Bond Yield Shifted"))
        return YieldCurveSegment::Type::BondYieldShifted;
    QL_FAIL("Yield curve segment type " << s << " not recognized");
}

std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::Type c) {
    if (c == YieldCurveSegment::Type::Zero) {
        return os << "Zero";
    } else if (c == YieldCurveSegment::Type::ZeroSpread) {
        return os << "Zero Spread";
    } else if (c == YieldCurveSegment::Type::Discount) {
        return os << "Discount";
    } else if (c == YieldCurveSegment::Type::Deposit) {
        return os << "Deposit";
    } else if (c == YieldCurveSegment::Type::FRA) {
        return os << "FRA";
    } else if (c == YieldCurveSegment::Type::Future) {
        return os << "Future";
    } else if (c == YieldCurveSegment::Type::OIS) {
        return os << "OIS";
    } else if (c == YieldCurveSegment::Type::Swap) {
        return os << "Swap";
    } else if (c == YieldCurveSegment::Type::AverageOIS) {
        return os << "Average OIS";
    } else if (c == YieldCurveSegment::Type::TenorBasis) {
        return os << "Tenor Basis Swap";
    } else if (c == YieldCurveSegment::Type::TenorBasisTwo) {
        return os << "Tenor Basis Two Swaps";
    } else if (c == YieldCurveSegment::Type::BMABasis) {
        return os << "BMA Basis Swap";
    } else if (c == YieldCurveSegment::Type::FXForward) {
        return os << "FX Forward";
    } else if (c == YieldCurveSegment::Type::CrossCcyBasis) {
        return os << "Cross Currency Basis Swap";
    } else if (c == YieldCurveSegment::Type::CrossCcyFixFloat) {
        return os << "Cross Currency Fix Float Swap";
    } else if (c == YieldCurveSegment::Type::DiscountRatio) {
        return os << "Discount Ratio";
    } else if (c == YieldCurveSegment::Type::FittedBond) {
        return os << "FittedBond";
    } else if (c == YieldCurveSegment::Type::YieldPlusDefault) {
        return os << "Yield Plus Default";
    } else if (c == YieldCurveSegment::Type::WeightedAverage) {
        return os << "Weighted Average";
    } else if (c == YieldCurveSegment::Type::IborFallback) {
        return os << "Ibor Fallback";
    } else if (c == YieldCurveSegment::Type::BondYieldShifted) {
        return os << "Bond Yield Shifted";
    } else {
        QL_FAIL("Unknonw YieldCurveSegment::Type value " << static_cast<std::size_t>(c));
    }
}

YieldCurveSegment::PillarChoice parsePillarChoice(const std::string& s) {
    if (s == "NoPillar")
        return YieldCurveSegment::PillarChoice::NoPillar;
    else if (s == "MaturityDate" || s == "MaturityPillarDate")
        return YieldCurveSegment::PillarChoice::MaturityDate;
    else if (s == "LastRelevantDate" || s == "LastRelevantPillarDate")
        return YieldCurveSegment::PillarChoice::LastRelevantDate;
    else if (s == "StartDate")
        return YieldCurveSegment::PillarChoice::StartDate;
    else if (s == "StartDateAndMaturityDate")
        return YieldCurveSegment::PillarChoice::StartDateAndMaturityDate;
    else if (s == "StartDateAndLastRelevantDate")
        return YieldCurveSegment::PillarChoice::StartDateAndLastRelevantDate;
    else {
        QL_FAIL("PillarChoice '" << s
                                 << "' not recognized, expected NoPillar, MaturityDate (or MaturityPillarDate), "
                                    "LastRelevantDate (or LastRelevantPillarDate), StartDate, "
                                    "StartDateAndMaturityDate, StartDateAndLastRelevantDate");
    }
}

std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::PillarChoice c) {
    if (c == YieldCurveSegment::PillarChoice::NoPillar) {
        return os << "NoPillar";
    } else if (c == YieldCurveSegment::PillarChoice::MaturityDate) {
        return os << "MaturityDate";
    } else if (c == YieldCurveSegment::PillarChoice::LastRelevantDate) {
        return os << "LastRelevantDate";
    } else if (c == YieldCurveSegment::PillarChoice::StartDate) {
        return os << "StartDate";
    } else if (c == YieldCurveSegment::PillarChoice::StartDateAndMaturityDate) {
        return os << "StartDateAndMaturityDate";
    } else if (c == YieldCurveSegment::PillarChoice::StartDateAndLastRelevantDate) {
        return os << "StartDateAndLastRelevantDate";
    } else {
        QL_FAIL("Unknonw PillarChoice value " << static_cast<std::size_t>(c));
    }
}

YieldCurveSegment::DuplicatePillarPolicy parseDuplicatePillarPolicy(const std::string& s) {
    if (s == "KeepLast")
        return YieldCurveSegment::DuplicatePillarPolicy::KeepLast;
    else if (s == "KeepFirst")
        return YieldCurveSegment::DuplicatePillarPolicy::KeepFirst;
    else if (s == "KeepAll")
        return YieldCurveSegment::DuplicatePillarPolicy::KeepAll;
    else if (s == "KeepDated")
        return YieldCurveSegment::DuplicatePillarPolicy::KeepDated;
    else if (s == "ThrowError")
        return YieldCurveSegment::DuplicatePillarPolicy::ThrowError;
    else {
        QL_FAIL("DuplicatePillarPolicy '"
                << s << "' not recognized, expected KeepLast, KeepFirst, KeepAll, KeepDated, ThrowError");
    }
}

std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::DuplicatePillarPolicy c) {
    if (c == YieldCurveSegment::DuplicatePillarPolicy::KeepLast) {
        return os << "KeepLast";
    } else if (c == YieldCurveSegment::DuplicatePillarPolicy::KeepFirst) {
        return os << "KeepFirst";
    } else if (c == YieldCurveSegment::DuplicatePillarPolicy::KeepAll) {
        return os << "KeepAll";
    } else if (c == YieldCurveSegment::DuplicatePillarPolicy::KeepDated) {
        return os << "KeepDated";
    } else if (c == YieldCurveSegment::DuplicatePillarPolicy::ThrowError) {
        return os << "ThrowError";
    } else {
        QL_FAIL("Unknonw DuplicatePillarPolicy value " << static_cast<std::size_t>(c));
    }
}


MporCashFlowMode parseMporCashFlowMode(const string& s){
    static map<string, MporCashFlowMode> m = {{"Unspecified", MporCashFlowMode::Unspecified},
                                              {"NonePay", MporCashFlowMode::NonePay},
                                              {"BothPay", MporCashFlowMode::BothPay},
                                              {"WePay", MporCashFlowMode::WePay},
                                              {"TheyPay", MporCashFlowMode::TheyPay}};
    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Mpor cash flow mode \"" << s << "\" not recognized");
    }
}
std::ostream& operator<<(std::ostream& out, MporCashFlowMode t) {
    if (t == MporCashFlowMode::Unspecified)
        out << "Unspecified";
    else if (t == MporCashFlowMode::NonePay)
        out << "NonePay";
    else if (t == MporCashFlowMode::BothPay)
        out << "BothPay";
    else if (t == MporCashFlowMode::WePay)
        out << "WePay";
    else if (t == MporCashFlowMode::TheyPay)
        out << "TheyPay";
    else
        QL_FAIL("Mpor cash flow mode not covered, expected one of 'Unspecified', 'NonePay', 'BothPay', 'WePay', "
                "'TheyPay'.");
    return out;
}


} // namespace data
} // namespace ore

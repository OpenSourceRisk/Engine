/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.
*/

#pragma once

#include <ored/configuration/commoditycurveconfig.hpp>
#include <ored/configuration/conventions.hpp>
#include <ored/configuration/yieldcurveconfig.hpp>
#include <ored/portfolio/types.hpp>
#include <ored/utilities/basicparsers.hpp>

#include <qle/cashflows/commoditycashflow.hpp>
#include <qle/time/dateutilities.hpp>

#include <ql/cashflows/cpicoupon.hpp>
#include <ql/cashflows/rateaveraging.hpp>
namespace QuantExt {
std::ostream& operator<<(std::ostream& os, QuantExt::CommodityQuantityFrequency cqf);
}

namespace ore {
namespace data {

enum class AmortizationType { None, FixedAmount, RelativeToInitialNotional, RelativeToPreviousNotional, Annuity,
                              LinearToMaturity };
AmortizationType parseAmortizationType(const std::string& s);
QuantLib::CPI::InterpolationType parseObservationInterpolation(const std::string& s);
QuantLib::RateAveraging::Type parseOvernightIndexFutureNettingType(const std::string& s);
std::ostream& operator<<(std::ostream& os, QuantLib::RateAveraging::Type t);
FutureConvention::DateGenerationRule parseFutureDateGenerationRule(const std::string& s);
std::ostream& operator<<(std::ostream& os, FutureConvention::DateGenerationRule t);
FutureConvention::MmFutureDate parseMmFutureDate(const std::string& s);
std::ostream& operator<<(std::ostream& os, FutureConvention::MmFutureDate t);
InflationSwapConvention::PublicationRoll parseInflationSwapPublicationRoll(const string& s);
std::ostream& operator<<(std::ostream& os, InflationSwapConvention::PublicationRoll pr);
CommodityFutureConvention::AveragingData::CalculationPeriod parseAveragingDataPeriod(const std::string& s);
std::ostream& operator<<(std::ostream& os, CommodityFutureConvention::AveragingData::CalculationPeriod cp);
PriceSegment::Type parsePriceSegmentType(const std::string& s);
std::ostream& operator<<(std::ostream& os, PriceSegment::Type pst);
QuantExt::CommodityQuantityFrequency parseCommodityQuantityFrequency(const std::string& s);

PaymentLag parsePaymentLag(const string& s);

enum class MomentType { Variance, Volatility };
MomentType parseMomentType(const std::string& s);

enum class CreditPortfolioSensitivityDecomposition { Underlying, NotionalWeighted, LossWeighted, DeltaWeighted };
CreditPortfolioSensitivityDecomposition parseCreditPortfolioSensitivityDecomposition(const std::string& s);
std::ostream& operator<<(std::ostream& os, const CreditPortfolioSensitivityDecomposition d);

YieldCurveSegment::Type parseYieldCurveSegment(const string& s);
std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::Type c);
YieldCurveSegment::PillarChoice parsePillarChoice(const std::string& s);
std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::PillarChoice c);
YieldCurveSegment::DuplicatePillarPolicy parseDuplicatePillarPolicy(const std::string& s);
std::ostream& operator<<(std::ostream& os, const YieldCurveSegment::DuplicatePillarPolicy c);

enum MporCashFlowMode { Unspecified, NonePay, BothPay, WePay, TheyPay };
MporCashFlowMode parseMporCashFlowMode(const std::string& s);
std::ostream& operator<<(std::ostream& os, MporCashFlowMode t);

} // namespace data
} // namespace ore

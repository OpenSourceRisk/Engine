/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/cashflowutils.hpp
    \brief Leg metadata and cashflow projection utilities
    \ingroup portfolio
*/

#pragma once

#include <ql/any.hpp>
#include <ql/cashflow.hpp>
#include <ql/handle.hpp>
#include <ql/time/date.hpp>
#include <ql/types.hpp>
#include <ql/utilities/null.hpp>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace QuantLib {
class CashFlow;
class YieldTermStructure;
class SwaptionVolatilityStructure;
class OptionletVolatilityStructure;
} // namespace QuantLib

namespace ore {
namespace data {

using QuantLib::Date;
using QuantLib::Null;
using QuantLib::Real;

/*! - "Report" generates cashflows suitable for the cashflow report, i.e., for informational purposes.

    - "Core" generates actually paid cashflows suitable for internal calculations. It is guaranteed, that
      "Core" produces past cashflows accurately. Ideally, it also projects cashflows appropriately, i.e.,
      as T-forward expectations, T = payment time, but this is not a hard requirement.
      Furthermore, "Core" only has to populate the fields in TradeCashflowData, not the additional ones in
      TradeCashfowReportData.

    Example: A swaption produces the underlying cashflows in mode "Report". In mode "Core", no cashflows will
    be produced unless the swaption is exercised. Upon exercise the cash settlement payment or the physical
    underlyhing flows will be produced.

    Furhtermore, "Core" will only populate the fields in TradeCashflowData below, while "Report" will
    populate the fields in TradeCashflowReportData. */

enum class CashflowDataMode { Core, Report };

class Market;

struct CashflowWindow {
    CashflowWindow(const QuantLib::Date& startDate, const QuantLib::Date& endDate);

    bool contains(const QuantLib::Date& payDate) const;

    QuantLib::Date startDate;
    QuantLib::Date endDate;
};

struct TradeCashflowData {
    QuantLib::Date payDate;
    QuantLib::Real amount;
    std::string currency;
};

struct TradeCashflowReportData : TradeCashflowData {
    QuantLib::Size cashflowNo;
    QuantLib::Size legNo;
    std::string flowType;
    double baseAmount;
    double coupon;
    double accrual;
    QuantLib::Date accrualStartDate;
    QuantLib::Date accrualEndDate;
    double accruedAmount;
    QuantLib::Date fixingDate;
    double fixingValue;
    double notional;
    double discountFactor;
    double discountFactorBase;
    double presentValue;
    double fxRateLocalBase;
    double presentValueBase;
    std::string baseCurrency;
    double floorStrike;
    double capStrike;
    double floorVolatility;
    double capVolatility;
    double effectiveFloorVolatility;
    double effectiveCapVolatility;
};

enum class LegCashflowInclusion { IfNoEngineCashflows, Never, Always };

struct LegInfo {
    QuantLib::Leg leg;
    std::string legCurrency;
    bool legPayer = false;
    LegCashflowInclusion legCashflowInclusion = LegCashflowInclusion::IfNoEngineCashflows;
};

std::vector<QuantLib::Leg> getLegs(const std::vector<LegInfo>& legInfo);
std::vector<std::string> getLegCurrencies(const std::vector<LegInfo>& legInfo);
std::vector<bool> getLegPayers(const std::vector<LegInfo>& legInfo);

// Populate TradeCashflowReportData based on CashFlow. Note: cashfowNo and legNo will _not_ be populated.
// Note: This method does not support includeOptionalData (mode Core / Report) or window
TradeCashflowReportData getCashflowReportData(QuantLib::ext::shared_ptr<QuantLib::CashFlow> ptrFlow, const bool payer,
    const double multiplier, const std::string& baseCcy, const std::string ccy, const QuantLib::Date asof,
    const QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>& discountCurveCcy, const double fxCcyBase,
    const std::function<QuantLib::ext::shared_ptr<QuantLib::SwaptionVolatilityStructure>(const std::string& qualifier)>&
        swaptionVol,
    const std::function<QuantLib::ext::shared_ptr<QuantLib::OptionletVolatilityStructure>(
        const std::string& qualifier)>& optionletVol,
    const std::string& overwriteFlowType = std::string(), const Real overwriteNotional = Null<Real>(),
    const QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>& discountCurveBaseCcy = nullptr);

// Populate TradeCashflowReportData based on Leg(s). Note: cashfowNo and legNo will _not_ be populated.
// Note: This method does not support includeOptionalData (mode Core / Report) or window
std::vector<TradeCashflowReportData> getCashflowReportData(const std::vector<QuantLib::Leg>& legs,
    const std::vector<bool>& payer, const std::vector<double>& multiplier, const std::string& baseCcy,
    const std::vector<std::string>& ccys, const QuantLib::Date asof,
    const std::vector<QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>>& discountCurvesCcy,
    const std::vector<double>& fxCcyBase,
    const std::function<QuantLib::ext::shared_ptr<QuantLib::SwaptionVolatilityStructure>(const std::string& qualifier)>&
        swaptionVol,
    const std::function<QuantLib::ext::shared_ptr<QuantLib::OptionletVolatilityStructure>(
        const std::string& qualifier)>& optionletVol,
    const std::vector<std::string>& overwriteFlowType = {}, const std::vector<Real>& overwriteNotional = {},
    const std::vector<QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>>& discountCurvesBaseCcy = {});

// Populate vector<TradeCashflowReportData> based on additional results map
bool populateReportDataFromAdditionalResults(std::vector<TradeCashflowReportData>& result,
    std::map<QuantLib::Size, QuantLib::Size>& cashflowNumber,
    const std::map<std::string, QuantLib::ext::any>& addResults, const QuantLib::Real multiplier,
    const std::string& baseCurrency, const std::string& npvCurrency,
    QuantLib::ext::shared_ptr<ore::data::Market> market,
    const QuantLib::Handle<QuantLib::YieldTermStructure>& specificDiscountCurve, const std::string& configuration,
    const bool includePastCashflows, const CashflowWindow* window = nullptr, const bool includeOptionalData = true);

// get the aggregated trade flows paid in (d0, d1], converted to baseCurrency using the given market and market
// configuration
Real getAggregateTradeFlows(const Date& d0, const Date& d1,
    const std::vector<ore::data::TradeCashflowReportData>& cashflows,
    const QuantLib::ext::shared_ptr<ore::data::Market>& market, const std::string& configuration,
    const std::string& baseCurrency);

// get the aggregated already-windowed trade flows, converted to baseCurrency
Real getAggregateTradeFlows(const std::vector<ore::data::TradeCashflowReportData>& cashflows,
    const QuantLib::ext::shared_ptr<ore::data::Market>& market, const std::string& configuration,
    const std::string& baseCurrency);

} // namespace data
} // namespace ore

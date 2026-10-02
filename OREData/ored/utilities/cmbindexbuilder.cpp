/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

#include <ored/utilities/cmbindexbuilder.hpp>

#include <ored/configuration/conventions.hpp>
#include <ored/portfolio/enginefactory.hpp>
#include <ored/portfolio/schedule.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/marketdata.hpp>
#include <ored/utilities/to_string.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

CMBIndexBuilder::CMBIndexBuilder(const std::string& cmbIndexName,
                                 const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory, const bool hasCreditRisk)
    : engineFactory_(engineFactory), hasCreditRisk_(hasCreditRisk) {

    // Expected cmbIndexName structure with at least three tokens, separated by "-", of the form CMB-FAMILY-TERM, for
    // example: CMB-US-CMT-5Y, CMB-US-TIPS-10Y, CMB-UK-GILT-5Y, CMB-DE-BUND-10Y
    auto [securityFamily, underlyingTerm] = getSecurityFamilyAndSuffix(cmbIndexName);
    securityFamily_ = securityFamily;
    underlyingPeriod_ = parsePeriod(underlyingTerm);

    // Get the generic bond reference data, notional 1, credit risk as specified, to extract the static bond data
    BondData bondData(securityFamily_, 1.0, hasCreditRisk_);
    bondData.populateFromBondReferenceData(engineFactory_->referenceData());
    QL_REQUIRE(bondData.coupons().size() == 1, "multiple reference bond legs not covered by the CMB index");
    QL_REQUIRE(bondData.coupons().front().schedule().rules().size() == 1,
               "multiple bond schedule rules not covered by the CMB index");
    QL_REQUIRE(bondData.coupons().front().schedule().dates().size() == 0,
               "dates based bond schedules not covered by the CMB index");

    // Get bond yield conventions
    auto ret = InstrumentConventions::instance().conventions()->get(securityFamily_, Convention::Type::BondYield);
    if (ret.first)
        conv_ = QuantLib::ext::dynamic_pointer_cast<BondYieldConvention>(ret.second);
    else {
        conv_ = QuantLib::ext::make_shared<BondYieldConvention>();
        ALOG("BondYield conventions not found for security " << securityFamily_ << ", falling back on defaults:"
             << " compounding=" << conv_->compoundingName() << ", priceType=" << conv_->priceTypeName()
             << ", accuracy=" << conv_->accuracy() << ", maxEvaluations=" << conv_->maxEvaluations()
             << ", guess=" << conv_->guess());
    }

    Schedule bondSchedule = makeSchedule(bondData.coupons().front().schedule());
    bondDayCounter_ = parseDayCounter(bondData.coupons().front().dayCounter());
    bondCurrency_ = parseCurrency(bondData.currency());
    bondCalendar_ = parseCalendar(bondData.calendar());
    bondSettlementDays_ = parseInteger(bondData.settlementDays());
    bondConvention_ = bondSchedule.businessDayConvention();
    bondEndOfMonth_ = bondSchedule.endOfMonth();
    bondFrequency_ = bondSchedule.tenor().frequency();
}

QuantLib::ext::shared_ptr<QuantExt::ConstantMaturityBondIndex> CMBIndexBuilder::bondIndex(const QuantLib::Date& fixingDate) const {

    // Building the index below does a reference-data lookup plus a full bond build/price, which is costly to
    // repeat; return a previously built index for this fixing date if we already have one.
    if (auto it = cache_.find(fixingDate); it != cache_.end())
        return it->second;

    // Construct the forward starting bond with start date = fixingDate and maturity = fixingDate + term
    BondData bondData(securityFamily_, 1.0, hasCreditRisk_);
    std::string startDate = to_string(fixingDate);
    std::string endDate = to_string(fixingDate + underlyingPeriod_);
    bondData.populateFromBondReferenceData(engineFactory_->referenceData(), startDate, endDate);

    Bond bondTrade(Envelope(), bondData);
    bondTrade.build(engineFactory_);
    auto bond = QuantLib::ext::dynamic_pointer_cast<QuantLib::Bond>(bondTrade.instrument()->qlInstrument());
    QL_REQUIRE(bond, "CMBIndexBuilder::bondIndex(): internal error, could not cast to QuantLib::Bond");

    auto index = QuantLib::ext::make_shared<QuantExt::ConstantMaturityBondIndex>(
        securityFamily_, underlyingPeriod_, bondSettlementDays_, bondCurrency_, bondCalendar_, 
        bondDayCounter_, bondConvention_, bondEndOfMonth_, bond, conv_->compounding(), bondFrequency_, 
        conv_->accuracy(), conv_->maxEvaluations(), conv_->guess(), conv_->priceType());
    cache_[fixingDate] = index;
    return index;
}

} // namespace data
} // namespace ore

/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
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

#include <ored/portfolio/optionwrapper.hpp>
#include <ql/option.hpp>
#include <ql/settings.hpp>

#include <algorithm>
#include <iostream>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>

using namespace QuantLib;
using namespace std;

namespace ore {
namespace data {

OptionWrapper::OptionWrapper(const QuantLib::ext::shared_ptr<Instrument>& inst, const std::string& npvCurrency,
    const std::string& discountCurve, const bool isLongOption, const std::vector<Date>& exerciseDate,
    const std::vector<Date>& settlementDate, const bool isPhysicalDelivery,
    const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>& undInst, const Real multiplier,
    const Real undMultiplier, const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments,
    const std::vector<Real>& additionalMultipliers, std::vector<LegInfo> legInfo)
    : InstrumentWrapper(inst, npvCurrency, discountCurve, multiplier * (isLongOption ? 1.0 : -1.0),
          additionalInstruments, additionalMultipliers, std::move(legInfo)),
      isLong_(isLongOption), isPhysicalDelivery_(isPhysicalDelivery), contractExerciseDates_(exerciseDate),
      effectiveExerciseDates_(exerciseDate), settlementDates_(settlementDate), underlyingInstruments_(undInst),
      activeUnderlyingInstrument_(undInst.at(0)), undMultiplier_(undMultiplier) {
    QL_REQUIRE(exerciseDate.size() == undInst.size(),
        "number of exercise dates (" << exerciseDate.size() << ") must be equal to underlying instrument vector size ("
                                     << undInst.size() << ")");
    QL_REQUIRE(exerciseDate.size() == settlementDate.size(),
        "number of exercise dates (" << exerciseDate.size() << ") must be equal to the number of settlement dates ("
                                     << settlementDate.size() << ")");
}

void OptionWrapper::initialise(const vector<Date>& dateGrid) {
    for (const auto& underlying : underlyingInstruments_)
        underlying->initialise(dateGrid);
    // set "effective" exercise dates which get used to determine exercise during cube valuation
    // this is necessary since there is no guarantee that actual exercise dates are included in
    // the valuation date grid
    Date today = Settings::instance().evaluationDate();
    initialisationDate_ = today;
    for (Size i = 0; i < contractExerciseDates_.size(); ++i) {
        effectiveExerciseDates_[i] = Null<Date>();
        if (contractExerciseDates_[i] > today && contractExerciseDates_[i] <= dateGrid.back()) {
            // Find the effective exercise date in our grid. We simulate the exercise just after the actual
            // exercise.This ensures that the QL instrument's NPV is a proper continuation value, i.e.
            // does not contain the possibility of exercising in to the underlying on the current exercise
            // date and can  therefore it be used as such in the exercise decision made in the exercise()
            // method of derived classes.
            auto it = std::lower_bound(dateGrid.begin(), dateGrid.end(), contractExerciseDates_[i]);
            effectiveExerciseDates_[i] = *it;
        }
    }
}

void OptionWrapper::reset() {
    for (const auto& underlying : underlyingInstruments_)
        underlying->reset();
    activeUnderlyingInstrument_ = underlyingInstruments_.front();
    exercised_ = false;
    exerciseDate_ = Date();
    exerciseSettlementDate_ = Date();
    exerciseValue_ = QuantLib::Null<Real>();
}

Real OptionWrapper::NPV() const {
    Real addNpv = additionalInstrumentsNPV();
    Date today = Settings::instance().evaluationDate();

    // make the exercise decision, if the trade was not exercised yet
    if (!exercised_) {
        auto it = std::lower_bound(effectiveExerciseDates_.begin(), effectiveExerciseDates_.end(), today);
        bool exerciseToday = it != effectiveExerciseDates_.end() && today == *it;
        if (exerciseToday && exercise()) {
            exercised_ = true;
            exerciseDate_ = today;
            exerciseSettlementDate_ = settlementDates_[std::distance(effectiveExerciseDates_.begin(), it)];
        }
    }

    // return the npv
    if (!exercised_) {
        return addNpv + getTimedNPV(instrument_) * multiplier();
    } else {
        if (isPhysicalDelivery_) {
            return addNpv + getTimedNPV(activeUnderlyingInstrument_) * (isLong() ? 1.0 : -1.0) * underlyingMultiplier();
        } else {
            if (detail::simple_event(exerciseSettlementDate_)
                    .hasOccurred(today, Settings::instance().includeTodaysCashFlows()))
                return 0.0;
            else
                return exerciseValue_ * (isLong() ? 1.0 : -1.0) + addNpv;
        }
    }
}

const std::map<std::string, QuantLib::ext::any>& OptionWrapper::additionalResults() const {
    NPV();
    return exercised_ ? activeUnderlyingInstrument_->additionalResults() : instrument_->additionalResults();
}


std::vector<TradeCashflowReportData> OptionWrapper::cashflows(const std::string& baseCurrency,
    const QuantLib::ext::shared_ptr<ore::data::Market>& market, const std::string& configuration,
    const bool includePastCashflows, const CashflowWindow* window, const CashflowDataMode mode) const {

    // in mode Report, just fall back on the default implementation of cashflows

    if (mode == CashflowDataMode::Report)
        return InstrumentWrapper::cashflows(baseCurrency, market, configuration, includePastCashflows, window, mode);

    // in mode Core, add premiums (identified by LegCashflowInclusion::Always), and if exercised either underlying flows
    // for physical exercise, or cash settlement amount for cash exercise

    Date asof = Settings::instance().evaluationDate();

    std::vector<TradeCashflowReportData> result;

    for(auto const& l : legInfo_) {
        if(l.legCashflowInclusion == LegCashflowInclusion::Always) {
            for (auto const& flow : l.leg) {
                if (window ? !window->contains(flow->date()) : (flow->hasOccurred(asof) && !includePastCashflows))
                    continue;
                result.emplace_back();
                result.back().payDate = flow->date();
                result.back().amount = (l.legPayer ? -1.0 : 1.0) * flow->amount() * multiplier();
                result.back().currency = l.legCurrency;
            }
        }
    }

    if(exercised_) {
        if (isPhysicalDelivery_) {
            auto tmp = activeUnderlyingInstrument_->cashflows(baseCurrency, market, configuration, includePastCashflows,
                window, mode);
            result.insert(result.end(), tmp.begin(), tmp.end());
        } else {
            if (window ? window->contains(exerciseSettlementDate_)
                       : !(detail::simple_event(exerciseSettlementDate_).hasOccurred(asof) && !includePastCashflows)) {
                // FIXME simplification: the exercise value might is not compounded to the settlement date and is not
                // separated into possible flow contributions (different currencies, different signs)
                result.emplace_back();
                result.back().payDate = exerciseSettlementDate_;
                result.back().amount = exerciseValue_ * (isLong() ? 1.0 : -1.0);
                result.back().currency = activeUnderlyingInstrument_->npvCurrency();
            }
        }
    }

    return result;
}

bool EuropeanOptionWrapper::exercise() const {
    if (!exercisable_)
        return false;
    exerciseValue_ = getTimedNPV(activeUnderlyingInstrument_) * underlyingMultiplier();
    return exerciseValue_ > 0.0;
}

bool AmericanOptionWrapper::exercise() const {
    if (!exercisable_)
        return false;
    if (Settings::instance().evaluationDate() == effectiveExerciseDates_.back()) {
        exerciseValue_ = getTimedNPV(activeUnderlyingInstrument_) * underlyingMultiplier();
        return exerciseValue_ > 0.0;
    } else {
        exerciseValue_ = getTimedNPV(activeUnderlyingInstrument_) * underlyingMultiplier();
        return exerciseValue_ > getTimedNPV(instrument_) * std::abs(multiplier());
    }
}

bool BermudanOptionWrapper::exercise() const {
    if (!exercisable_)
        return false;

    // set active underlying instrument
    Date today = Settings::instance().evaluationDate();
    for (Size i = 0; i < effectiveExerciseDates_.size(); ++i) {
        if (today == effectiveExerciseDates_[i]) {
            activeUnderlyingInstrument_ = underlyingInstruments_[i];
            break;
        }
    }
    exerciseValue_ = getTimedNPV(activeUnderlyingInstrument_) * underlyingMultiplier();
    return exerciseValue_ > getTimedNPV(instrument_) * std::abs(multiplier());
}

} // namespace data
} // namespace ore

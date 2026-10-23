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
#include <qle/instruments/cashflowresults.hpp>
#include <ql/option.hpp>
#include <ql/settings.hpp>

#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <algorithm>
#include <iostream>

using namespace QuantLib;
using namespace std;

namespace ore {
namespace data {

OptionWrapper::OptionWrapper(const QuantLib::ext::shared_ptr<Instrument>& inst, const bool isLongOption,
                             const std::vector<Date>& exerciseDate, const std::vector<Date>& settlementDate,
                             const bool isPhysicalDelivery,
                             const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>& undInst, const Real multiplier,
                             const Real undMultiplier,
                             const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments,
                             const std::vector<Real>& additionalMultipliers, std::vector<LegInfo> legInfo)
    : InstrumentWrapper(inst, multiplier, additionalInstruments, additionalMultipliers, std::move(legInfo)), isLong_(isLongOption),
      isPhysicalDelivery_(isPhysicalDelivery), contractExerciseDates_(exerciseDate),
      effectiveExerciseDates_(exerciseDate), settlementDates_(settlementDate), underlyingInstruments_(undInst),
      activeUnderlyingInstrument_(undInst.at(0)), multiplier2_(isLong_ ? 1.0 : -1.0), undMultiplier_(undMultiplier),
      exercised_(false), exercisable_(true), exerciseDate_(Date()), settlementDate_(Date()) {
    QL_REQUIRE(exerciseDate.size() == undInst.size(), "number of exercise dates ("
                                                          << exerciseDate.size()
                                                          << ") must be equal to underlying instrument vector size ("
                                                          << undInst.size() << ")");

    QL_REQUIRE(exerciseDate.size() == settlementDate.size(), "number of exercise dates ("
                                                          << exerciseDate.size()
                                                          << ") must be equal to the number of settlement dates ("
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
    settlementDate_ = Date();
    cachedExerciseValue_ = QuantLib::Null<Real>();
    exerciseAdditionalResults_.clear();
}

Real OptionWrapper::NPV() const {
    Real addNPV = additionalInstrumentsNPV();

    Date today = Settings::instance().evaluationDate();
    if (!exercised_) {

        const auto isExerciseDate = [this, today](Size i) {
            return today == effectiveExerciseDates_[i] ||
                   (effectiveExerciseDates_[i] == Null<Date>() && initialisationDate_ != Date() &&
                    contractExerciseDates_[i] > initialisationDate_ && contractExerciseDates_[i] <= today);
        };

        bool exerciseToday = false;
        for (Size i = 0; i < effectiveExerciseDates_.size() && !exerciseToday; ++i)
            exerciseToday = isExerciseDate(i);

	if (!exerciseToday) {
	    // Cache NPV along the path for later exercise with cash settlement,
	    // i.e. as a proxy for the cash settlement amount if the instrument isn't priced on exercise date anymore
	    cachedNpv_ = multiplier2() * getTimedNPV(instrument_) * multiplier_;
	}
	else {
	    // now exercise if we are one an exercise date
	    for (Size i = 0; i < effectiveExerciseDates_.size(); ++i) {
	        if (isExerciseDate(i)) {
		    if (exercise()) {
		        exercised_ = true;
			exerciseDate_ = today;
			settlementDate_ = settlementDates_[i];
                        multiplier2_ *= undMultiplier_;
			// update the cached NPV if available on exercise date
			if (!instrument_->isExpired())
			    cachedNpv_ = multiplier2() * getTimedNPV(instrument_) * multiplier_;
		    }
		}
	    }
	}
    }
    
    if (exercised_) {
        if (isPhysicalDelivery_) {
            Real npv = multiplier2() * getTimedNPV(activeUnderlyingInstrument_);
            return npv + addNPV;
	}
	else { // cash settlement
	    ext::optional<bool> inc = Settings::instance().includeTodaysCashFlows();
	    if (detail::simple_event(settlementDate_).hasOccurred(today, inc))
	        return 0.0;
	    else
	        return cachedNpv_ + addNPV;
	}
    } else {
        // if not exercised we just return the original option's NPV
        Real npv = multiplier2() * getTimedNPV(instrument_) * multiplier_;
        return npv + addNPV;
    }
}

const std::map<std::string, QuantLib::ext::any>& OptionWrapper::additionalResults() const {
    static std::map<std::string, QuantLib::ext::any> emptyMap;
    NPV();
    if (exercised_) {
        if (activeUnderlyingInstrument_ == nullptr)
            return emptyMap;
        if (isPhysicalDelivery_)
            return activeUnderlyingInstrument_->additionalResults();

        exerciseAdditionalResults_ = activeUnderlyingInstrument_->additionalResults();
        auto cashflows = exerciseAdditionalResults_.find("cashFlowResults");
        bool hasExerciseCashflow = false;
        if (cashflows != exerciseAdditionalResults_.end()) {
            const auto& results =
                ext::any_cast<const std::vector<QuantExt::CashFlowResults>&>(cashflows->second);
            hasExerciseCashflow =
                std::any_of(results.begin(), results.end(),
                            [](const QuantExt::CashFlowResults& result) { return result.type == "Exercise"; });
        }
        if (!hasExerciseCashflow && cachedExerciseValue_ != Null<Real>()) {
            QL_REQUIRE(!close(undMultiplier_, 0.0),
                       "OptionWrapper::additionalResults(): underlying multiplier must be non-zero");
            QuantExt::CashFlowResults result;
            result.amount = cachedExerciseValue_ / undMultiplier_;
            result.payDate = settlementDate_;
            result.type = "Exercise";
            exerciseAdditionalResults_["cashFlowResults"] = std::vector<QuantExt::CashFlowResults>{result};
        }
        return exerciseAdditionalResults_;
    }

    exerciseAdditionalResults_ = instrument_->additionalResults();
    auto cashflows = exerciseAdditionalResults_.find("cashFlowResults");
    if (cashflows != exerciseAdditionalResults_.end() && initialisationDate_ != Date()) {
        auto results = ext::any_cast<std::vector<QuantExt::CashFlowResults>>(cashflows->second);
        results.erase(std::remove_if(results.begin(), results.end(),
                                     [](const QuantExt::CashFlowResults& result) {
                                         return result.type == "Exercise";
                                     }),
                      results.end());
        if (results.empty())
            exerciseAdditionalResults_.erase(cashflows);
        else
            cashflows->second = results;
    }
    return exerciseAdditionalResults_;
}

bool EuropeanOptionWrapper::exercise() const {
    if (!exercisable_)
        return false;

    // for European Exercise, we only require that underlying has positive PV
    Real value = getTimedNPV(activeUnderlyingInstrument_) * undMultiplier_;
    cachedExerciseValue_ = value;
    return value > 0.0;
}

bool AmericanOptionWrapper::exercise() const {
    if (!exercisable_)
        return false;

    if (Settings::instance().evaluationDate() == effectiveExerciseDates_.back()) {
        Real value = getTimedNPV(activeUnderlyingInstrument_) * undMultiplier_;
	cachedExerciseValue_ = value;
        return value > 0.0;
    } else {
        Real value = getTimedNPV(activeUnderlyingInstrument_) * undMultiplier_ - getTimedNPV(instrument_) * multiplier_;
	cachedExerciseValue_ = value;
        return value > 0.0;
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

    Real value = getTimedNPV(activeUnderlyingInstrument_) * undMultiplier_ - getTimedNPV(instrument_) * multiplier_;
    cachedExerciseValue_ = value;
    
    return value > 0.0;
}
} // namespace data
} // namespace ore

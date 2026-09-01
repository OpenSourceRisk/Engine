/*
 Copyright (C) 2018 Quaternion Risk Management Ltd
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

#include <qle/pricingengines/crossccyswapengine.hpp>
#include <qle/termstructures/crossccybasismtmresetswaphelper.hpp>
#include <qle/utilities/ratehelpers.hpp>

#include <ql/cashflows/iborcoupon.hpp>
#include <ql/utilities/null_deleter.hpp>

#include <boost/make_shared.hpp>

namespace QuantExt {

CrossCcyBasisMtMResetSwapHelper::CrossCcyBasisMtMResetSwapHelper(
    const Handle<Quote>& spreadQuote, const Handle<Quote>& spotFX, Natural settlementDays,
    const Calendar& settlementCalendar, const Period& swapTenor, BusinessDayConvention rollConvention,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& foreignCcyIndex,
    const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& domesticCcyIndex,
    const Handle<YieldTermStructure>& foreignCcyDiscountCurve,
    const Handle<YieldTermStructure>& domesticCcyDiscountCurve, const bool foreignIndexGiven,
    const bool domesticIndexGiven, const bool foreignDiscountCurveGiven, const bool domesticDiscountCurveGiven,
    const Handle<YieldTermStructure>& foreignCcyFxFwdRateCurve,
    const Handle<YieldTermStructure>& domesticCcyFxFwdRateCurve, bool eom, bool spreadOnForeignCcy,
    QuantLib::ext::optional<Period> foreignTenor, QuantLib::ext::optional<Period> domesticTenor, Size foreignPaymentLag,
    Size domesticPaymentLag, const std::vector<Natural>& spotFXSettleDaysVec,
    const std::vector<Calendar>& spotFXSettleCalendarVec, QuantLib::ext::optional<bool> foreignIncludeSpread,
    QuantLib::ext::optional<Period> foreignLookback, QuantLib::ext::optional<Size> foreignFixingDays,
    QuantLib::ext::optional<Size> foreignRateCutoff, QuantLib::ext::optional<bool> foreignIsAveraged,
    QuantLib::ext::optional<bool> domesticIncludeSpread, QuantLib::ext::optional<Period> domesticLookback,
    QuantLib::ext::optional<Size> domesticFixingDays, QuantLib::ext::optional<Size> domesticRateCutoff,
    QuantLib::ext::optional<bool> domesticIsAveraged, const bool telescopicValueDates,
    const QuantLib::Pillar::Choice pillarChoice, const QuantLib::Date& customPillarDate,
    QuantLib::ext::optional<bool> foreignObservationShift, QuantLib::ext::optional<bool> domesticObservationShift,
    QuantLib::ext::optional<FxSettlementConvention> settlementConvention)
    : RelativeDateRateHelper(spreadQuote), spotFX_(spotFX), settlementDays_(settlementDays),
      settlementCalendar_(settlementCalendar), swapTenor_(swapTenor), rollConvention_(rollConvention),
      foreignCcyIndex_(foreignCcyIndex), domesticCcyIndex_(domesticCcyIndex),
      foreignCcyDiscountCurve_(foreignCcyDiscountCurve), domesticCcyDiscountCurve_(domesticCcyDiscountCurve),
      foreignIndexGiven_(foreignIndexGiven), domesticIndexGiven_(domesticIndexGiven),
      foreignDiscountCurveGiven_(foreignDiscountCurveGiven), domesticDiscountCurveGiven_(domesticDiscountCurveGiven),
      foreignCcyFxFwdRateCurve_(foreignCcyFxFwdRateCurve), domesticCcyFxFwdRateCurve_(domesticCcyFxFwdRateCurve),
      eom_(eom), spreadOnForeignCcy_(spreadOnForeignCcy),
      foreignTenor_(foreignTenor ? *foreignTenor : foreignCcyIndex_->tenor()),
      domesticTenor_(domesticTenor ? *domesticTenor : domesticCcyIndex_->tenor()),
      foreignPaymentLag_(foreignPaymentLag), domesticPaymentLag_(domesticPaymentLag),
      spotFXSettleDaysVec_(spotFXSettleDaysVec), spotFXSettleCalendarVec_(spotFXSettleCalendarVec),
      foreignIncludeSpread_(foreignIncludeSpread), foreignLookback_(foreignLookback),
      foreignFixingDays_(foreignFixingDays), foreignRateCutoff_(foreignRateCutoff),
      foreignIsAveraged_(foreignIsAveraged), foreignObservationShift_(foreignObservationShift),
      domesticIncludeSpread_(domesticIncludeSpread), domesticLookback_(domesticLookback),
      domesticFixingDays_(domesticFixingDays), domesticRateCutoff_(domesticRateCutoff),
      domesticIsAveraged_(domesticIsAveraged), domesticObservationShift_(domesticObservationShift),
      settlementConvention_(std::move(settlementConvention)), telescopicValueDates_(telescopicValueDates),
      pillarChoice_(pillarChoice) {

    foreignCurrency_ = foreignCcyIndex_->currency();
    domesticCurrency_ = domesticCcyIndex_->currency();
    QL_REQUIRE(foreignCurrency_ != domesticCurrency_,
               "matching currencies not allowed on CrossCcyBasisMtMResetSwapHelper");

    QL_REQUIRE(
        !(foreignIndexGiven_ && domesticIndexGiven_ && foreignDiscountCurveGiven_ && domesticDiscountCurveGiven_),
        "CrossCcyBasisMtMResetSwapHelper - Have all curves, nothing to solve for.");

    /* Link the curve being bootstrapped to the index if the index has
    no projection curve */
    if (foreignIndexGiven_ && foreignDiscountCurveGiven_) {
        if (!domesticIndexGiven_) {
            domesticCcyIndex_ = domesticCcyIndex_->clone(termStructureHandle_);
            domesticCcyIndex_->unregisterWith(termStructureHandle_);
        }
        // if we have both index and discounting curve on foreign leg,
        // check foreignCcyFxFwdRateCurve and link it to foreign discount curve if empty
        // (we are bootstrapping on domestic leg in this instance, so foreign leg needs to be fully determined
        if (foreignCcyFxFwdRateCurve_.empty())
            foreignCcyFxFwdRateCurve_ = foreignCcyDiscountCurve_;
    } else if (domesticIndexGiven_ && domesticDiscountCurveGiven_) {
        if (!foreignIndexGiven_) {
            foreignCcyIndex_ = foreignCcyIndex_->clone(termStructureHandle_);
            foreignCcyIndex_->unregisterWith(termStructureHandle_);
        }
        // if we have both index and discounting curve on domestic leg,
        // check domesticCcyFxFwdRateCurve and link it to domestic discount curve if empty
        // (we are bootstrapping on foreign leg in this instance, so domestic leg needs to be fully determined
        if (domesticCcyFxFwdRateCurve_.empty())
            domesticCcyFxFwdRateCurve_ = domesticCcyDiscountCurve_;
    } else {
        QL_FAIL("Need one leg of the cross currency basis swap to "
                "have all of its curves.");
    }

    registerWith(spotFX_);
    registerWith(domesticCcyIndex_);
    registerWith(foreignCcyIndex_);
    registerWith(foreignCcyDiscountCurve_);
    registerWith(domesticCcyDiscountCurve_);
    registerWith(foreignCcyFxFwdRateCurve_);
    registerWith(domesticCcyFxFwdRateCurve_);

    pillarDate_ = customPillarDate;

    initializeDates();
}

void CrossCcyBasisMtMResetSwapHelper::initializeDates() {

    Date refDate = evaluationDate_;
    // if the evaluation date is not a business day
    // then move to the next business day
    refDate = settlementCalendar_.adjust(refDate);

    Date settlementDate = settlementCalendar_.advance(refDate, settlementDays_, Days);
    Date maturityDate = settlementDate + swapTenor_;

    // calc spotFXSettleDate
    Date spotFXSettleDate;
    if (!settlementConvention_) {
        spotFXSettleDate = refDate;
        Size numSpotFXSettleDays = spotFXSettleDaysVec_.size(); // guaranteed to be at least 1
        for (Size i = 0; i < numSpotFXSettleDays; i++) {
            // Guaranteed here that spotFXSettleDaysVec_ and spotFXSettleCalendarVec_ have the same size
            spotFXSettleDate = spotFXSettleCalendarVec_[i].advance(spotFXSettleDate, spotFXSettleDaysVec_[i], Days);
        }
    } else {
        // Note, no adjustment of the evaluation date here.
        spotFXSettleDate = spotDate(*settlementConvention_, evaluationDate_);
    }

    Schedule foreignLegSchedule = MakeSchedule()
                                      .from(settlementDate)
                                      .to(maturityDate)
                                      .withTenor(foreignTenor_)
                                      .withCalendar(settlementCalendar_)
                                      .withConvention(rollConvention_)
                                      .endOfMonth(eom_);

    Schedule domesticLegSchedule = MakeSchedule()
                                       .from(settlementDate)
                                       .to(maturityDate)
                                       .withTenor(domesticTenor_)
                                       .withCalendar(settlementCalendar_)
                                       .withConvention(rollConvention_)
                                       .endOfMonth(eom_);

    Real foreignNominal = 1.0;

    // build an FX index for forward rate projection (TODO - review settlement and calendar)
    // If settlementConvention_ has been passed in, the FX index calendar etc. should be ok.
    // Don't know why in the original code spotFXSettleDaysVec_ and spotFXSettleCalendarVec_ are vectors. There is only 
    // one spotFX_ quote so I would have expected a single FX spot days and spot calendar in line with the FX 
    // conventions used elsewhere in the code. In any case, if settlementConvention_ is provided, they are ignored.
    QuantLib::ext::shared_ptr<FxIndex> fxIdx = QuantLib::ext::make_shared<FxIndex>("dummy", settlementDays_,
        foreignCurrency_, domesticCurrency_, settlementCalendar_, spotFX_, foreignCcyFxFwdRateCurveRLH_,
        domesticCcyFxFwdRateCurveRLH_, true, settlementConvention_);

    swap_ = QuantLib::ext::make_shared<CrossCcyBasisMtMResetSwap>(
        foreignNominal, foreignCurrency_, foreignLegSchedule, foreignCcyIndex_,
        !spreadOnForeignCcy_ || quote().empty() || !quote()->isValid() ? 0.0 : quote()->value(), domesticCurrency_,
        domesticLegSchedule, domesticCcyIndex_,
        spreadOnForeignCcy_ || quote().empty() || !quote()->isValid() ? 0.0 : quote()->value(), fxIdx, true,
        foreignPaymentLag_, domesticPaymentLag_, foreignIncludeSpread_, foreignLookback_, foreignFixingDays_,
        foreignRateCutoff_, foreignIsAveraged_, domesticIncludeSpread_, domesticLookback_, domesticFixingDays_,
        domesticRateCutoff_, domesticIsAveraged_, telescopicValueDates_, true, foreignObservationShift_,
        domesticObservationShift_);

    QuantLib::ext::shared_ptr<PricingEngine> engine = QuantLib::ext::make_shared<CrossCcySwapEngine>(
        domesticCurrency_, domesticDiscountRLH_, foreignCurrency_, foreignDiscountRLH_, spotFX_, QuantLib::ext::nullopt,
        Date(), Date(), spotFXSettleDate);
    swap_->setPricingEngine(engine);

    earliestDate_ = swap_->startDate();
    maturityDate_ = swap_->maturityDate();
    latestRelevantDate_ = determineLatestRelevantDate(swap_->legs(), {!foreignIndexGiven_, !domesticIndexGiven_});
    latestDate_ = pillarDate_ =
        determinePillarDate(pillarDate_, pillarChoice_, earliestDate_, maturityDate_, latestRelevantDate_);
}

void CrossCcyBasisMtMResetSwapHelper::setTermStructure(YieldTermStructure* t) {

    bool observer = false;
    QuantLib::ext::shared_ptr<YieldTermStructure> temp(t, null_deleter());

    termStructureHandle_.linkTo(temp, observer);

    if (!foreignDiscountCurveGiven_)
        foreignDiscountRLH_.linkTo(temp, observer);
    else
        foreignDiscountRLH_.linkTo(*foreignCcyDiscountCurve_, observer);

    if (!domesticDiscountCurveGiven_)
        domesticDiscountRLH_.linkTo(temp, observer);
    else
        domesticDiscountRLH_.linkTo(*domesticCcyDiscountCurve_, observer);

    // the below are the curves used for FX forward rate projection (for the resetting cashflows)
    if (foreignCcyFxFwdRateCurve_.empty())
        foreignCcyFxFwdRateCurveRLH_.linkTo(temp, observer);
    else
        foreignCcyFxFwdRateCurveRLH_.linkTo(*foreignCcyFxFwdRateCurve_, observer);

    if (domesticCcyFxFwdRateCurve_.empty())
        domesticCcyFxFwdRateCurveRLH_.linkTo(temp, observer);
    else
        domesticCcyFxFwdRateCurveRLH_.linkTo(*domesticCcyFxFwdRateCurve_, observer);

    RelativeDateRateHelper::setTermStructure(t);
}

Real CrossCcyBasisMtMResetSwapHelper::impliedQuote() const {
    QL_REQUIRE(termStructure_, "Term structure needs to be set");
    swap_->deepUpdate();
    if (spreadOnForeignCcy_)
        return swap_->fairForeignSpread();
    else
        return swap_->fairDomesticSpread();
}

void CrossCcyBasisMtMResetSwapHelper::accept(AcyclicVisitor& v) {
    Visitor<CrossCcyBasisMtMResetSwapHelper>* v1 = dynamic_cast<Visitor<CrossCcyBasisMtMResetSwapHelper>*>(&v);
    if (v1)
        v1->visit(*this);
    else
        RateHelper::accept(v);
}
} // namespace QuantExt

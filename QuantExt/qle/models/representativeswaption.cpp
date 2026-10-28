/*
 Copyright (C) 2019 Quaternion Risk Management Ltd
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

#include <qle/models/representativeswaption.hpp>

#include <qle/cashflows/averageonindexedcoupon.hpp>
#include <qle/cashflows/averageonindexedcouponpricer.hpp>
#include <qle/cashflows/overnightindexedcoupon.hpp>
#include <qle/indexes/fallbackiborindex.hpp>
#include <qle/models/irlgm1fpiecewiseconstanthullwhiteadaptor.hpp>

#include <ql/cashflows/cashflows.hpp>
#include <ql/cashflows/couponpricer.hpp>
#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/cashflows/iborcoupon.hpp>
#include <ql/cashflows/overnightindexedcoupon.hpp>
#include <ql/cashflows/simplecashflow.hpp>
#include <ql/exercise.hpp>
#include <ql/experimental/coupons/strippedcapflooredcoupon.hpp>
#include <ql/instruments/makeois.hpp>
#include <ql/instruments/makevanillaswap.hpp>
#include <ql/math/optimization/costfunction.hpp>
#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/pricingengines/swap/discountingswapengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/daycounters/actualactual.hpp>

namespace QuantExt {

QuantLib::ext::shared_ptr<IborIndex> stripFallbackIndex(const QuantLib::ext::shared_ptr<IborIndex>& i) {
    if (auto f = QuantLib::ext::dynamic_pointer_cast<FallbackIborIndex>(i)) {
        return QuantLib::ext::make_shared<IborIndex>(f->familyName(), f->tenor(), f->fixingDays(), f->currency(),
                                                     f->fixingCalendar(), f->businessDayConvention(), f->endOfMonth(),
                                                     f->dayCounter(), f->forwardingTermStructure());
    } else {
        return i;
    }
}

RepresentativeSwaptionMatcher::RepresentativeSwaptionMatcher(
    const std::vector<Leg>& underlying, const std::vector<bool>& isPayer,
    const QuantLib::ext::shared_ptr<SwapIndex>& swapIndexBase, const bool useUnderlyingIborIndex,
    const Handle<YieldTermStructure>& discountCurve, const Real reversion, const Real volatility, const Real flatRate)
    : underlying_(underlying), isPayer_(isPayer), swapIndexBase_(swapIndexBase),
      useUnderlyingIborIndex_(useUnderlyingIborIndex), discountCurve_(discountCurve), reversion_(reversion),
      volatility_(volatility), flatRate_(flatRate) {

    // set up flat curve, if we want that
    Handle<YieldTermStructure> flatCurve;
    if (flatRate != Null<Real>()) {
        flatCurve = Handle<YieldTermStructure>(
            QuantLib::ext::make_shared<FlatForward>(0, NullCalendar(), flatRate_, ActualActual(ActualActual::ISDA)));
    }

    // determine last cashflow date of underlying
    Date maturityDate = Date::minDate();
    for (auto const& l : underlying)
        for (auto const& c : l)
            maturityDate = std::max(c->date(), maturityDate);
    QL_REQUIRE(maturityDate > discountCurve->referenceDate(), "underlying maturity ("
                                                                  << maturityDate << ") must be gt reference date ("
                                                                  << discountCurve_->referenceDate() << ")");

    // set up model
    model_ = QuantLib::Handle<LGM>(
        QuantLib::ext::make_shared<LGM>(QuantLib::ext::make_shared<IrLgm1fPiecewiseConstantHullWhiteAdaptor>(
            swapIndexBase_->currency(), flatCurve.empty() ? discountCurve_ : flatCurve, Array(), Array(1, volatility_),
            Array(), Array(1, reversion_))));

    // build underlying leg with its ibor / ois coupons linked to model forward curves
    QuantLib::ext::shared_ptr<IborIndex> modelIborIndexToUse, iborIndexToUse;
    for (Size l = 0; l < underlying_.size(); ++l) {
        for (auto c : underlying_[l]) {
            // unpack cap / floored coupons, we match the underlying in the end
            if (auto s = QuantLib::ext::dynamic_pointer_cast<QuantLib::StrippedCappedFlooredCoupon>(c)) {
                c = s->underlying();
            }
            if (auto cf = QuantLib::ext::dynamic_pointer_cast<QuantLib::CappedFlooredCoupon>(c)) {
                c = cf->underlying();
            }
            if (auto cfon = QuantLib::ext::dynamic_pointer_cast<CappedFlooredOvernightIndexedCoupon>(c)) {
                c = cfon->underlying();
            }
            if (auto cfon = QuantLib::ext::dynamic_pointer_cast<CappedFlooredAverageONIndexedCoupon>(c)) {
                c = cfon->underlying();
            }
            if (auto i = QuantLib::ext::dynamic_pointer_cast<IborCoupon>(c)) {
                // standard ibor coupon
                QL_REQUIRE(!i->isInArrears(), "RepresentativeSwaptionMatcher: can not handle in arrears fixing");
                QuantLib::ext::shared_ptr<ModelImpliedYtsFwdFwdCorrected> y;
                auto fc = modelForwardCurves_.find(i->iborIndex()->name());
                if (fc != modelForwardCurves_.end())
                    y = fc->second;
                else {
                    y = QuantLib::ext::make_shared<ModelImpliedYtsFwdFwdCorrected>(
                        Handle<IrModel>(model_.currentLink()),
                        flatCurve.empty() ? i->iborIndex()->forwardingTermStructure() : flatCurve);
                    modelForwardCurves_[i->iborIndex()->name()] = y;
                }
                auto iborIndexLinkedToModelCurve =
                    stripFallbackIndex(i->iborIndex()->clone(Handle<YieldTermStructure>(y)));
                auto tmp = QuantLib::ext::make_shared<IborCoupon>(
                    i->date(), i->nominal(), i->accrualStartDate(), i->accrualEndDate(), i->fixingDays(),
                    iborIndexLinkedToModelCurve, i->gearing(), i->spread(), i->referencePeriodStart(),
                    i->referencePeriodEnd(), i->dayCounter(), false);
                tmp->setPricer(QuantLib::ext::make_shared<BlackIborCouponPricer>());
                modelLinkedUnderlying_.push_back(tmp);
                if (modelIborIndexToUse == nullptr) {
                    modelIborIndexToUse = iborIndexLinkedToModelCurve;
                    iborIndexToUse = i->iborIndex();
                }
            } else if (auto o = ext::dynamic_pointer_cast<QuantExt::OvernightIndexedCouponBase>(c)) {
                auto onIndex = o->overnightIndex();
                QL_REQUIRE(onIndex, "internal error: could not cast o->index() to overnightIndex");
                QuantLib::ext::shared_ptr<ModelImpliedYtsFwdFwdCorrected> y;
                auto fc = modelForwardCurves_.find(onIndex->name());
                if (fc != modelForwardCurves_.end())
                    y = fc->second;
                else {
                    y = QuantLib::ext::make_shared<ModelImpliedYtsFwdFwdCorrected>(
                        Handle<IrModel>(model_.currentLink()),
                        flatCurve.empty() ? onIndex->forwardingTermStructure() : flatCurve);
                    modelForwardCurves_[onIndex->name()] = y;
                }
                auto onIndexLinkedToModelCurve =
                    QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(onIndex->clone(Handle<YieldTermStructure>(y)));
                QL_REQUIRE(onIndexLinkedToModelCurve,
                           "internal error: could not cast onIndex->clone() to OvernightIndex");

                auto tmp = OvernightCouponBuilder(o->rateType(), o->date(), o->nominal(), o->accrualStartDate(),
                                                  o->accrualEndDate(), onIndexLinkedToModelCurve)
                               .withGearing(o->gearing())
                               .withSpread(o->spread())
                               .withRefPeriodStart(o->referencePeriodStart())
                               .withRefPeriodEnd(o->referencePeriodEnd())
                               .withDayCounter(o->dayCounter())
                               .withIncludeSpread(o->includeSpread())
                               .withLookback(o->lookback())
                               .withRateCutoff(o->rateCutoff())
                               .withFixingDays(o->fixingDays())
                               .withRateComputationStart(o->rateComputationStartDate())
                               .withRateComputationEnd(o->rateComputationEndDate())
                               .withObservationShift(o->observationShift())
                               .build();

                modelLinkedUnderlying_.push_back(tmp);
                if (modelIborIndexToUse == nullptr) {
                    modelIborIndexToUse = onIndexLinkedToModelCurve;
                    iborIndexToUse = o->overnightIndex();
                }

            } else if (ext::dynamic_pointer_cast<FixedRateCoupon>(c) || ext::dynamic_pointer_cast<SimpleCashFlow>(c)) {
                // fixed coupon or simple cashflow
                modelLinkedUnderlying_.push_back(c);
            } else {
                QL_FAIL("RepresentativeSwaptionMatcher: unsupported coupon type");
            }
            modelLinkedUnderlyingIsPayer_.push_back(isPayer[l]);
        }
    }

    // build model linked discounting curve
    modelDiscountCurve_ = QuantLib::ext::make_shared<ModelImpliedYtsFwdFwdCorrected>(
        Handle<IrModel>(model_.currentLink()), flatCurve.empty() ? discountCurve_ : flatCurve);

    // identify the ibor index to use for the matching
    if (modelIborIndexToUse == nullptr || !useUnderlyingIborIndex_) {
        auto fc = modelForwardCurves_.find(swapIndexBase_->iborIndex()->name());
        if (fc != modelForwardCurves_.end()) {
            modelIborIndexToUse = swapIndexBase_->iborIndex()->clone(Handle<YieldTermStructure>(fc->second));
        } else {
            auto y = QuantLib::ext::make_shared<ModelImpliedYtsFwdFwdCorrected>(
                Handle<IrModel>(model_.currentLink()),
                flatCurve.empty() ? swapIndexBase_->iborIndex()->forwardingTermStructure() : flatCurve);
            modelIborIndexToUse = swapIndexBase_->iborIndex()->clone(Handle<YieldTermStructure>(y));
            modelForwardCurves_[swapIndexBase_->iborIndex()->name()] = y;
        }
        iborIndexToUse = swapIndexBase_->iborIndex();
    }

    // build model linked swap index base
    modelSwapIndexForwardCurve_ = QuantLib::ext::dynamic_pointer_cast<ModelImpliedYtsFwdFwdCorrected>(
        *modelIborIndexToUse->forwardingTermStructure());
    QL_REQUIRE(modelSwapIndexForwardCurve_,
               "internal error: could not cast modelIborIndexToUse->forwardingTermStructure() to "
               "ModelImpliedYtsFwdFwdCorrected");
    modelSwapIndexDiscountCurve_ = QuantLib::ext::make_shared<ModelImpliedYtsFwdFwdCorrected>(
        Handle<IrModel>(model_.currentLink()),
        flatCurve.empty() ? (swapIndexBase_->discountingTermStructure().empty()
                                ? modelIborIndexToUse->forwardingTermStructure()
                                : swapIndexBase_->discountingTermStructure())
                         : flatCurve);

    if (auto on = QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(iborIndexToUse)) {
        auto modelOn = QuantLib::ext::dynamic_pointer_cast<OvernightIndex>(modelIborIndexToUse);
        QL_REQUIRE(modelOn, "internal error: iborIndexToUse is overnight, but modelIborIndexToUse is not.");
        swapIndexBaseFinal_ = QuantLib::ext::make_shared<OvernightIndexedSwapIndex>(
            swapIndexBase_->familyName(), swapIndexBase_->tenor(), swapIndexBase_->fixingDays(),
            swapIndexBase_->currency(), on, false, QuantLib::RateAveraging::Compound, swapIndexBase_->fixedLegTenor(),
            discountCurve_);
        modelSwapIndexBase_ = QuantLib::ext::make_shared<OvernightIndexedSwapIndex>(
            swapIndexBase_->familyName(), swapIndexBase_->tenor(), swapIndexBase_->fixingDays(),
            swapIndexBase_->currency(), modelOn, false, QuantLib::RateAveraging::Compound,
            swapIndexBase_->fixedLegTenor(), Handle<YieldTermStructure>(modelSwapIndexDiscountCurve_));
    } else {
        swapIndexBaseFinal_ = QuantLib::ext::make_shared<SwapIndex>(
            swapIndexBase_->familyName(), swapIndexBase_->tenor(), swapIndexBase_->fixingDays(),
            swapIndexBase_->currency(), swapIndexBase_->fixingCalendar(), swapIndexBase_->fixedLegTenor(),
            swapIndexBase_->fixedLegConvention(), swapIndexBase_->dayCounter(), iborIndexToUse, discountCurve_);
        modelSwapIndexBase_ = QuantLib::ext::make_shared<SwapIndex>(
            swapIndexBase_->familyName(), swapIndexBase_->tenor(), swapIndexBase_->fixingDays(),
            swapIndexBase_->currency(), swapIndexBase_->fixingCalendar(), swapIndexBase_->fixedLegTenor(),
            swapIndexBase_->fixedLegConvention(), swapIndexBase_->dayCounter(), modelIborIndexToUse,
            Handle<YieldTermStructure>(modelSwapIndexDiscountCurve_));
    }
}

namespace {
bool includeCashflow(const QuantLib::ext::shared_ptr<CashFlow>& f, const Date& exerciseDate,
                     const RepresentativeSwaptionMatcher::InclusionCriterion criterion) {
    switch (criterion) {
    case RepresentativeSwaptionMatcher::InclusionCriterion::AccrualStartGeqExercise:
        if (auto c = QuantLib::ext::dynamic_pointer_cast<Coupon>(f))
            return c->accrualStartDate() >= exerciseDate;
    case RepresentativeSwaptionMatcher::InclusionCriterion::PayDateGtExercise:
        return f->date() > exerciseDate;
    default:
        QL_FAIL("unknown inclusiong criterion");
    }
}
} // namespace

QuantLib::ext::shared_ptr<Swaption>
RepresentativeSwaptionMatcher::representativeSwaption(Date exerciseDate, const InclusionCriterion criterion) {

    QL_REQUIRE(exerciseDate > discountCurve_->referenceDate(),
               "exerciseDate (" << exerciseDate << ") must be greater than reference date ("
                                << discountCurve_->referenceDate() << ")");

    // shift size for derivative computation

    constexpr static Real h = 1.0E-4;

    exerciseDate = swapIndexBase_->fixingCalendar().adjust(exerciseDate);

    // build leg containing all coupons with pay date > exerciseDate

    Date today = discountCurve_->referenceDate();
    Leg effectiveLeg;
    Real additionalDeterministicNpv = 0.0;
    std::vector<bool> effectiveIsPayer;
    for (Size c = 0; c < modelLinkedUnderlying_.size(); ++c) {
        auto const& cf = modelLinkedUnderlying_[c];
        if (!includeCashflow(cf, exerciseDate, criterion))
            continue;
        if (auto i = QuantLib::ext::dynamic_pointer_cast<IborCoupon>(cf)) {
            if (today <= i->fixingDate() && i->fixingDate() < exerciseDate) {

                // an ibor coupon with today <= fixing date < exerciseDate is modified such that the fixing date is on
                // (or due to holiday adjustments shortly after) the exercise date; the nominal is adjusted such that
                // the effective accrual time remains the same
                // if on the other hand the fixing date is in the past, the historic fixing is required

                Calendar cal = i->iborIndex()->fixingCalendar();
                Date newAccrualStart = cal.advance(cal.adjust(exerciseDate), i->fixingDays() * Days);
                Date newAccrualEnd = std::max(i->accrualEndDate(), newAccrualStart + 1);
                Real newAccrualTime = i->dayCounter().yearFraction(newAccrualStart, newAccrualEnd);
                Real oldAccrualTime = i->dayCounter().yearFraction(i->accrualStartDate(), i->accrualEndDate());
                auto tmp = QuantLib::ext::make_shared<IborCoupon>(
                    i->date(), i->nominal() * oldAccrualTime / newAccrualTime, newAccrualStart, newAccrualEnd,
                    i->fixingDays(), i->iborIndex(), i->gearing(), i->spread(), i->referencePeriodStart(),
                    i->referencePeriodEnd(), i->dayCounter(), false);
                tmp->setPricer(QuantLib::ext::make_shared<BlackIborCouponPricer>());
                effectiveLeg.push_back(tmp);
                effectiveIsPayer.push_back(modelLinkedUnderlyingIsPayer_[c]);
            } else {
                // leave the ibor coupon as is
                effectiveLeg.push_back(cf);
                effectiveIsPayer.push_back(modelLinkedUnderlyingIsPayer_[c]);
            }
        } else if (auto o = ext::dynamic_pointer_cast<OvernightIndexedCouponBase>(cf)) {

            if (o->fixingDates().empty())
                continue;

            // For an OIS coupon, we keep the original coupon, if the first fixing date >= exercise date
            if (o->fixingDates().front() >= exerciseDate) {
                if (o->rateType() != OvernightIndexedCouponBase::Type::Averaging)
                    o->setPricer(ext::make_shared<QuantExt::OvernightIndexedCouponPricer>());
                else
                    o->setPricer(ext::make_shared<QuantExt::AverageONIndexedCouponPricer>());
                effectiveLeg.push_back(o);
                effectiveIsPayer.push_back(modelLinkedUnderlyingIsPayer_[c]);
            } else {

                // For an OIS coupon with first fixing date <= exercise date, represent
                // a) fixing dates < today via a fixed cashflow
                // b) fixing dates >= today via a float cashflow
                // For b) keep fixing dates >= exerciseDate only, but at least one fixing date and scale the result
                // to the full rate period associated to b). Furthermore, the accrual period will be the same as
                // the rate computation (value dates) period
                Real accrualToRatePeriodRatio = 1.0;
                if (o->rateComputationStartDate() != Null<Date>() && o->rateComputationEndDate() != Null<Date>()) {
                    accrualToRatePeriodRatio =
                        o->dayCounter().yearFraction(o->accrualStartDate(), o->accrualEndDate()) /
                        o->dayCounter().yearFraction(o->rateComputationStartDate(), o->rateComputationEndDate());
                }
                Date firstFixingDate = o->fixingDates().front();
                if (firstFixingDate < today) {
                    Date firstValueDate = valueDate(firstFixingDate, o);
                    Date lastFixingDateBeforeToday =
                        *std::next(std::lower_bound(o->fixingDates().begin(), o->fixingDates().end(), today), -1);
                    Date lastValueDateBeforeToday = valueDate(lastFixingDateBeforeToday, o);
                    if (lastValueDateBeforeToday > firstValueDate) {
                        Real effNtl = o->nominal() * accrualToRatePeriodRatio;
                        auto tmp = OvernightCouponBuilder(o->rateType(), o->date(), effNtl, firstValueDate,
                                                          lastValueDateBeforeToday, o->overnightIndex())
                                       .withGearing(o->gearing())
                                       .withSpread(o->spread())
                                       .withRefPeriodStart(o->referencePeriodStart())
                                       .withRefPeriodEnd(o->referencePeriodEnd())
                                       .withDayCounter(o->dayCounter())
                                       .withIncludeSpread(o->includeSpread())
                                       .withRateCutoff(o->rateCutoff())
                                       .withFixingDays(o->fixingDays())
                                       .build();

                        additionalDeterministicNpv += discountCurve_->discount(tmp->date()) * tmp->amount();
                    }
                }

                // Only way that we can add something here and not fail in the overnight coupon pricers is that we
                // have no underlying overnight period value dates \in [today, exerciseDate) because the reference date of
                // the yield curves is set to exerciseDate below for some reason and we will ask the yield curve for a
                // discount factor at the value date for projection. This in turn gives a negative time error from the
                // yield curve.
                if (o->valueDates().back() > exerciseDate) {
                    const auto& fixDates = o->fixingDates();
                    const auto& valDates = o->valueDates();
                    const auto& intDates = o->interestDates();
                    auto dc = o->dayCounter();
                    // The interest date associated with the first fixing date >= today.
                    auto ffgtIdx = distance(fixDates.begin(), lower_bound(fixDates.begin(), fixDates.end(), today));
                    Date ffgtIntDate = intDates[ffgtIdx];
                    // Interest date associated with the first value date >= exerciseDate, where exerciseDate is the
                    // reference date of yield curve below that will be used in the pricer. This will be the start date
                    // of the coupon.
                    auto fvgeIdx = distance(valDates.begin(), lower_bound(valDates.begin(), valDates.end(), exerciseDate));
                    Date startDate = intDates[fvgeIdx];
                    // Construct coupon and scaling factor.
                    Date lastIntDate = intDates.back();
                    Date endDate = std::max(lastIntDate, startDate + 1);
                    Real factor = dc.yearFraction(ffgtIntDate, lastIntDate) / dc.yearFraction(startDate, endDate);
                    Real effNtl = o->nominal() * accrualToRatePeriodRatio * factor;
                    auto tmp = OvernightCouponBuilder(o->rateType(), o->date(), effNtl, startDate, endDate,
                                                      o->overnightIndex())
                                   .withGearing(o->gearing())
                                   .withSpread(o->spread())
                                   .withRefPeriodStart(o->referencePeriodStart())
                                   .withRefPeriodEnd(o->referencePeriodEnd())
                                   .withDayCounter(o->dayCounter())
                                   .withIncludeSpread(o->includeSpread())
                                   .withRateCutoff(o->rateCutoff())
                                   .withFixingDays(o->fixingDays())
                                   .build();

                    effectiveLeg.push_back(tmp);
                    effectiveIsPayer.push_back(modelLinkedUnderlyingIsPayer_[c]);
                }
            }
        } else if (ext::dynamic_pointer_cast<FixedRateCoupon>(cf) || ext::dynamic_pointer_cast<SimpleCashFlow>(cf)) {
            effectiveLeg.push_back(cf);
            effectiveIsPayer.push_back(modelLinkedUnderlyingIsPayer_[c]);
        } else {
            QL_FAIL("internal error: coupon type in modelLinkedUnderlying_ not supported in representativeSwaption()");
        }
    }

    if (effectiveLeg.empty())
        return QuantLib::ext::shared_ptr<Swaption>();

    // compute exercise time (the dc of the discount curve defines the date => time mapping by convention)
    Real t_ex = discountCurve_->timeFromReference(exerciseDate);

    // use T = t_ex - forward measure for all calculations instead of original LGM measure
    model_->parametrization()->shift() = -model_->parametrization()->H(t_ex);

    // initial guess for strike = nominal weighted fixed rate of coupons
    Real nominalSum = 0.0, nominalSumAbs = 0.0, strikeGuess = 0.0;
    Size nCpns = 0;
    for (Size c = 0; c < modelLinkedUnderlying_.size(); ++c) {
        if (auto f = QuantLib::ext::dynamic_pointer_cast<FixedRateCoupon>(modelLinkedUnderlying_[c])) {
            strikeGuess += f->rate() * std::abs(f->nominal());
            nominalSum += f->nominal() * (modelLinkedUnderlyingIsPayer_[c] ? -1.0 : 1.0);
            nominalSumAbs += std::abs(f->nominal());
            nCpns++;
        }
    }

    Real nominalGuess = nominalSum / static_cast<Real>(nCpns);
    if (close_enough(nominalSumAbs, 0.0))
        strikeGuess = 0.01; // default guess
    else
        strikeGuess /= nominalSumAbs;

    // initial guess for maturity = maturity of last cashflow
    Real maturityGuess =
        ActualActual(ActualActual::ISDA).yearFraction(exerciseDate, CashFlows::maturityDate(modelLinkedUnderlying_));

    // target function, input components are nominal, strike, maturity, output rel. error in npv, delta, gamma
    struct Matcher : public CostFunction {
        QuantLib::ext::shared_ptr<FixedVsFloatingSwap>
        underlyingSwap(const QuantLib::ext::shared_ptr<SwapIndex> swapIndexBase, const Period& maturity) const {
            // match SwapIndex::underlyingSwap() resp. OvernightIndexedSwapIndex::underlyingSwap()
            // enforce that no historical fixings are used
            QuantLib::ext::shared_ptr<FixedVsFloatingSwap> result;
            bool pastFixingRequired;
            Date effectiveDate = swapIndexBase->valueDate(exerciseDate);
            do {
                if (auto on = QuantLib::ext::dynamic_pointer_cast<OvernightIndexedSwapIndex>(swapIndexBase)) {
                    result = MakeOIS(maturity, on->overnightIndex(), 0.0)
                                 .withEffectiveDate(effectiveDate)
                                 .withFixedLegDayCount(on->dayCounter())
                                 .withPaymentFrequency(on->fixedLegTenor().frequency())
                                 .receiveFixed(true)
                                 .withNominal(1.0)
                                 .operator QuantLib::ext::shared_ptr<OvernightIndexedSwap>();
                } else {
                    result = MakeVanillaSwap(maturity, swapIndexBase->iborIndex(), 0.0)
                                 .withEffectiveDate(effectiveDate)
                                 .withFixedLegCalendar(swapIndexBase->fixingCalendar())
                                 .withFixedLegDayCount(swapIndexBase->dayCounter())
                                 .withFixedLegTenor(swapIndexBase->fixedLegTenor())
                                 .withFixedLegConvention(swapIndexBase->fixedLegConvention())
                                 .withFixedLegTerminationDateConvention(swapIndexBase->fixedLegConvention())
                                 .receiveFixed(true)
                                 .withNominal(1.0)
                                 .operator QuantLib::ext::shared_ptr<VanillaSwap>();
                }
                if (auto ibor = QuantLib::ext::dynamic_pointer_cast<IborCoupon>(result->floatingLeg().front())) {
                    pastFixingRequired = ibor->fixingDate() < exerciseDate;
                } else if (auto on = QuantLib::ext::dynamic_pointer_cast<QuantLib::OvernightIndexedCoupon>(
                               result->floatingLeg().front())) {
                    pastFixingRequired = on->fixingDates().front() < exerciseDate;
                } else {
                    QL_FAIL("internal error: matcher FixedVsFloatingSwap floating leg coupon is not IborCoupon or "
                            "OvernightIndexedCoupon");
                }
                effectiveDate = swapIndexBase->fixingCalendar().advance(effectiveDate, 1 * Days);
            } while (pastFixingRequired);
            return result;
        }
        void setState(const Real state) const {
            for (auto const& c : modelCurves)
                c->state(Array{state});
        }
        std::tuple<Size, Real> periodFromTime(Real t) const {
            t *= 12.0;
            Size months = static_cast<Size>(std::floor(t));
            Real alpha = t - static_cast<Real>(months);
            return std::make_tuple(months, alpha);
        }
        Array values(const Array& x) const override {
            Real maturityTime = std::min(x[2] * x[2], maxMaturityTime);
            // bracket continuous maturity between two discrete tenors rounded to whole months
            // this is essential to provide a smooth target function
            Size months;
            Real alpha;
            std::tie(months, alpha) = periodFromTime(maturityTime);
            RawResult rawResult;
            // do we have a cached result?
            auto res = cachedRawResults.find(months);
            if (res != cachedRawResults.end()) {
                rawResult = res->second;
            } else {
                Period lowerMaturity = months * Months;
                Period upperMaturity = lowerMaturity + 1 * Months;
                // generate candidate underlying and compute npv for states 0,+h,-h with chosen stepsize
                QuantLib::ext::shared_ptr<FixedVsFloatingSwap> underlyingLower, underlyingUpper;
                if (lowerMaturity > 0 * Months)
                    underlyingLower = underlyingSwap(modelSwapIndexBase, lowerMaturity);
                underlyingUpper = underlyingSwap(modelSwapIndexBase, upperMaturity);
                if (underlyingLower)
                    underlyingLower->setPricingEngine(engine);
                underlyingUpper->setPricingEngine(engine);
                setState(0.0);
                rawResult.npv0_l = underlyingLower ? underlyingLower->NPV() : 0.0;
                rawResult.bps0_l = underlyingLower ? underlyingLower->fixedLegBPS() * 1.0E4 : 0.0;
                rawResult.npv0_u = underlyingUpper->NPV();
                rawResult.bps0_u = underlyingUpper->fixedLegBPS() * 1.0E4;
                setState(h);
                rawResult.npvu_l = underlyingLower ? underlyingLower->NPV() : 0.0;
                rawResult.bpsu_l = underlyingLower ? underlyingLower->fixedLegBPS() * 1.0E4 : 0.0;
                rawResult.npvu_u = underlyingUpper->NPV();
                rawResult.bpsu_u = underlyingUpper->fixedLegBPS() * 1.0E4;
                setState(-h);
                rawResult.npvd_l = underlyingLower ? underlyingLower->NPV() : 0.0;
                rawResult.bpsd_l = underlyingLower ? underlyingLower->fixedLegBPS() * 1.0E4 : 0.0;
                rawResult.npvd_u = underlyingUpper->NPV();
                rawResult.bpsd_u = underlyingUpper->fixedLegBPS() * 1.0E4;
                cachedRawResults[months] = rawResult;
            }
            // compute npv of lower and upper underlying
            Real v0_l = x[0] * (rawResult.npv0_l + rawResult.bps0_l * x[1]);
            Real v0_u = x[0] * (rawResult.npv0_u + rawResult.bps0_u * x[1]);
            Real vu_l = x[0] * (rawResult.npvu_l + rawResult.bpsu_l * x[1]);
            Real vu_u = x[0] * (rawResult.npvu_u + rawResult.bpsu_u * x[1]);
            Real vd_l = x[0] * (rawResult.npvd_l + rawResult.bpsd_l * x[1]);
            Real vd_u = x[0] * (rawResult.npvd_u + rawResult.bpsd_u * x[1]);
            // compute interpolated npv
            Real v0 = v0_l * (1.0 - alpha) + v0_u * alpha;
            Real vu = vu_l * (1.0 - alpha) + vu_u * alpha;
            Real vd = vd_l * (1.0 - alpha) + vd_u * alpha;
            // compute delta and gamma w.r.t. model state
            Real delta = (vu - vd) / (2.0 * h);
            Real gamma = (vu + vd) / (h * h);
            // return target function
            Array target{(v0 - npv_target) / delta_target, (delta - delta_target) / delta_target,
                         (gamma - gamma_target) / gamma_target};
            return target;
        }
        // to be provided
        Real h;
        Date exerciseDate;
        Real maxMaturityTime;
        QuantLib::ext::shared_ptr<SwapIndex> modelSwapIndexBase;
        QuantLib::ext::shared_ptr<PricingEngine> engine;
        std::set<QuantLib::ext::shared_ptr<ModelImpliedYtsFwdFwdCorrected>> modelCurves;
        Real npv_target, delta_target, gamma_target;
        // internal
        struct RawResult {
            double npv0_l, npvu_l, npvd_l, bps0_l, bpsu_l, bpsd_l;
            double npv0_u, npvu_u, npvd_u, bps0_u, bpsu_u, bpsd_u;
        };
        mutable std::map<Size, RawResult> cachedRawResults;
    };

    // init target function
    Matcher matcher;
    matcher.h = h;
    // limit max maturity time such that we are safe anyway
    matcher.maxMaturityTime = discountCurve_->dayCounter().yearFraction(exerciseDate, Date::maxDate() - 365);
    matcher.exerciseDate = exerciseDate;
    matcher.modelSwapIndexBase = modelSwapIndexBase_;
    matcher.engine = QuantLib::ext::make_shared<DiscountingSwapEngine>(Handle<YieldTermStructure>(modelDiscountCurve_),
                                                                       false, exerciseDate, exerciseDate);
    for (auto const& c : modelForwardCurves_)
        matcher.modelCurves.insert(c.second);
    matcher.modelCurves.insert(modelDiscountCurve_);
    matcher.modelCurves.insert(modelSwapIndexForwardCurve_);
    matcher.modelCurves.insert(modelSwapIndexDiscountCurve_);

    // set reference date in model curves
    for (auto const& c : matcher.modelCurves)
        c->referenceDate(exerciseDate);

    // compute exotic underlying npv, delta, gamma and set as target
    Leg rec, pay;
    for (Size c = 0; c < effectiveLeg.size(); ++c) {
        if (effectiveIsPayer[c])
            pay.push_back(effectiveLeg[c]);
        else
            rec.push_back(effectiveLeg[c]);
    }
    Swap exotic(pay, rec);
    exotic.setPricingEngine(matcher.engine);
    Real v0 = exotic.NPV();
    matcher.setState(h);
    Real vu = exotic.NPV();
    matcher.setState(-h);
    Real vd = exotic.NPV();
    matcher.npv_target = v0 + additionalDeterministicNpv;
    matcher.delta_target = (vu - vd) / (2.0 * h);
    matcher.gamma_target = (vu + vd) / (h * h);

    // set up optimizer and run it
    NoConstraint constraint;
    Array guess{nominalGuess, strikeGuess, std::sqrt(maturityGuess)};
    Problem problem(matcher, constraint, guess);
    LevenbergMarquardt opt;
    EndCriteria ec(1000, 20, 1E-8, 1E-8, 1E-8);
    opt.minimize(problem, ec);

    // extract result and return it
    Array x = problem.currentValue();
    Real nominal = x[0];
    Real strike = x[1];
    Size months;
    Real alpha;
    std::tie(months, alpha) = matcher.periodFromTime(std::min(x[2] * x[2], matcher.maxMaturityTime));
    Size nMonths = std::max<Size>(1, (months + static_cast<Size>(std::round(alpha))));
    Period maturity = nMonths * Months;
    // rescale notional to adjust for the difference between the calibrated maturity and the actual maturity we set
    nominal *= x[2] * x[2] * 12.0 / static_cast<Real>(nMonths);

    QuantLib::ext::shared_ptr<FixedVsFloatingSwap> underlying;
    if (auto on = QuantLib::ext::dynamic_pointer_cast<OvernightIndexedSwapIndex>(swapIndexBaseFinal_)) {
        underlying = MakeOIS(maturity, on->overnightIndex(), strike)
                         .withEffectiveDate(on->valueDate(exerciseDate))
                         .withFixedLegDayCount(on->dayCounter())
                         .withPaymentFrequency(on->fixedLegTenor().frequency())
                         .receiveFixed(nominal > 0.0)
                         .withNominal(std::abs(nominal))
                         .operator QuantLib::ext::shared_ptr<OvernightIndexedSwap>();
    } else {
        underlying = MakeVanillaSwap(maturity, swapIndexBaseFinal_->iborIndex(), strike)
                         .withEffectiveDate(swapIndexBaseFinal_->valueDate(exerciseDate))
                         .withFixedLegCalendar(swapIndexBaseFinal_->fixingCalendar())
                         .withFixedLegDayCount(swapIndexBaseFinal_->dayCounter())
                         .withFixedLegTenor(swapIndexBaseFinal_->fixedLegTenor())
                         .withFixedLegConvention(swapIndexBaseFinal_->fixedLegConvention())
                         .withFixedLegTerminationDateConvention(swapIndexBaseFinal_->fixedLegConvention())
                         .receiveFixed(nominal > 0.0)
                         .withNominal(std::abs(nominal))
                         .operator QuantLib::ext::shared_ptr<VanillaSwap>();
    }

    underlying->setPricingEngine(QuantLib::ext::make_shared<DiscountingSwapEngine>(discountCurve_));
    return QuantLib::ext::make_shared<Swaption>(underlying, QuantLib::ext::make_shared<EuropeanExercise>(exerciseDate));
}

QuantLib::Date
RepresentativeSwaptionMatcher::valueDate(const QuantLib::Date& fixingDate,
                                         const QuantLib::ext::shared_ptr<QuantLib::FloatingRateCoupon>& cpn) const {
    return cpn->index()->fixingCalendar().advance(fixingDate, cpn->fixingDays(), Days, Following);
}
} // namespace QuantExt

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

/*! \file ored/portfolio/optionwrapper.hpp
    \brief Wrapper for option instruments, tracks whether option has been exercised or not
    \ingroup tradedata
*/

#pragma once

#include <ored/portfolio/instrumentwrapper.hpp>

#include <ql/instrument.hpp>

namespace ore {
namespace data {

//! Option Wrapper
/*!
  Wrapper Class for Options
  Prices underlying instrument if option has been exercised
  Handles Physical and Cash Settlement

  \ingroup tradedata
*/
class OptionWrapper : public InstrumentWrapper {
public:
    //! Constructor
    OptionWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const std::string& npvCurrency,
        const std::string& discountCurve, const bool isLongOption, const std::vector<QuantLib::Date>& exerciseDate,
        const std::vector<QuantLib::Date>& settlementDate, const bool isPhysicalDelivery,
        const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>& undInst,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(), std::vector<LegInfo> legInfo = {});

    //! \name InstrumentWrapper interface
    //@{
    void initialise(const std::vector<QuantLib::Date>& dates) override;
    void reset() override;
    QuantLib::Real NPV() const override;
    const std::map<std::string, QuantLib::ext::any>& additionalResults() const override;
    void updateQlInstruments() override {
        for (QuantLib::Size i = 0; i < underlyingInstruments_.size(); ++i)
            underlyingInstruments_[i]->updateQlInstruments();
        InstrumentWrapper::updateQlInstruments();
    }
    bool isOption() override { return true; }
    std::vector<TradeCashflowReportData> cashflows(const std::string& baseCurrency,
        const QuantLib::ext::shared_ptr<ore::data::Market>& market, const std::string& configuration,
        const bool includePastCashflows, const CashflowWindow* window, const CashflowDataMode mode) const override;
    //@}

    //! return the underlying wrappers
    const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>& underlyingInstruments() const {
        return underlyingInstruments_;
    }

    /*! return the active underlying instrument
        Pass true if you trigger a calculation on the returned instrument and want to record
        the timing for that calculation. If in doubt whether a calculation is triggered, pass false. */
    const QuantLib::ext::shared_ptr<InstrumentWrapper>& activeUnderlyingInstrument(const bool calculate = false) const {
        if (calculate && activeUnderlyingInstrument_ != nullptr) {
            getTimedNPV(activeUnderlyingInstrument_);
        }
        return activeUnderlyingInstrument_;
    }

    //! return true if option is long, false if option is short
    bool isLong() const { return isLong_; }

    //! return true if option is exercised
    bool isExercised() const { return exercised_; }

    //! return true for physical delivery, false for cash settlement
    bool isPhysicalDelivery() const { return isPhysicalDelivery_; }

    //! the underlying multiplier, this does not contain a sign from being the option long or short
    Real underlyingMultiplier() const { return undMultiplier_; }

    //! disable exercise decisions
    void enableExercise() { exercisable_ = true; }

    //! enable exercise decisions
    void disableExercise() { exercisable_ = false; }

    //! can be null or filled with potential exercise value even if not exercised
    Real exerciseValue() const { return exerciseValue_; }

    //! is the option exercised?
    bool exercised() const { return exercised_; }

    //! the exercise date, if exercised
    const QuantLib::Date& exerciseDate() const { return exerciseDate_; }

    //! the exercise settlement date, if exercised
    const QuantLib::Date& exerciseSettlementDate() const { return exerciseSettlementDate_; }

protected:
    virtual bool exercise() const = 0;

    bool isLong_ = true;
    bool isPhysicalDelivery_ = true;
    std::vector<QuantLib::Date> contractExerciseDates_;
    std::vector<QuantLib::Date> effectiveExerciseDates_;
    std::vector<QuantLib::Date> settlementDates_;
    std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>> underlyingInstruments_;
    mutable QuantLib::ext::shared_ptr<InstrumentWrapper> activeUnderlyingInstrument_;
    Real undMultiplier_ = 1.0;
    mutable bool exercised_ = false;
    bool exercisable_ = true;
    QuantLib::Date initialisationDate_;
    mutable QuantLib::Date exerciseDate_;
    mutable QuantLib::Date exerciseSettlementDate_;
    mutable Real exerciseValue_ = QuantLib::Null<Real>();
};

//! European Option Wrapper
/*! A European Option Wrapper will exercise if the underlying NPV is positive
 */
class EuropeanOptionWrapper : public OptionWrapper {
public:
    EuropeanOptionWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const std::string& npvCurrency,
        const std::string& discountCurve, const bool isLongOption, const QuantLib::Date& exerciseDate,
        const QuantLib::Date& settlementDate, const bool isPhysicalDelivery,
        const QuantLib::ext::shared_ptr<InstrumentWrapper>& undInst,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(), std::vector<LegInfo> legInfo = {})
        : OptionWrapper(inst, npvCurrency, discountCurve, isLongOption, std::vector<QuantLib::Date>(1, exerciseDate),
              std::vector<QuantLib::Date>(1, settlementDate), isPhysicalDelivery,
              std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>(1, undInst), multiplier, undMultiplier,
              additionalInstruments, additionalMultipliers, std::move(legInfo)) {}

protected:
    bool exercise() const override;
};

//! American Option Wrapper
/*! An American Option Wrapper will exercise whenever the underlying NPV is greater than
  the option NPV. On the last date it will exercise if the underlying is positive.
 */
class AmericanOptionWrapper : public OptionWrapper {
public:
    AmericanOptionWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const std::string& npvCurrency,
        const std::string& discountCurve, const bool isLongOption, const QuantLib::Date& exerciseDate,
        const QuantLib::Date& settlementDate, const bool isPhysicalDelivery,
        const QuantLib::ext::shared_ptr<InstrumentWrapper>& undInst,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(), std::vector<LegInfo> legInfo = {})
        : OptionWrapper(inst, npvCurrency, discountCurve, isLongOption, std::vector<QuantLib::Date>(1, exerciseDate),
              std::vector<QuantLib::Date>(1, settlementDate), isPhysicalDelivery,
              std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>(1, undInst), multiplier, undMultiplier,
              additionalInstruments, additionalMultipliers, std::move(legInfo)) {}

protected:
    bool exercise() const override;
};

//! Bermudan Option Wrapper
/*! A Bermudan Option Wrapper will exercise when the relevant underlying's NPV exceeds the
 *  option NPV. If only one exercise date is remaining, an analytic European pricing engine is used.
 */
class BermudanOptionWrapper : public OptionWrapper {
public:
    BermudanOptionWrapper(const QuantLib::ext::shared_ptr<QuantLib::Instrument>& inst, const std::string& npvCurrency,
        const std::string& discountCurve, const bool isLongOption, const std::vector<QuantLib::Date>& exerciseDates,
        const std::vector<QuantLib::Date>& settlementDates, const bool isPhysicalDelivery,
        const std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>& undInsts,
        // multiplier as seen from the option holder
        const Real multiplier = 1.0,
        // undMultiplier w.r.t. underlying as seen from the option holder
        const Real undMultiplier = 1.0,
        const std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>& additionalInstruments =
            std::vector<QuantLib::ext::shared_ptr<QuantLib::Instrument>>(),
        const std::vector<Real>& additionalMultipliers = std::vector<Real>(), std::vector<LegInfo> legInfo = {})
        : OptionWrapper(inst, npvCurrency, discountCurve, isLongOption, exerciseDates, settlementDates,
              isPhysicalDelivery, undInsts, multiplier, undMultiplier, additionalInstruments, additionalMultipliers,
              std::move(legInfo)) {
        QL_REQUIRE(exerciseDates.size() == undInsts.size(),
                   "sizes of exercise date and underlying instrument vectors do not match");
    }

protected:
    bool exercise() const override;

private:
    /*! Check if European engine can be used */
    bool convertToEuropean() const;
    QuantLib::ext::shared_ptr<InstrumentWrapper> getUnderlying() const;
};
} // namespace data
} // namespace ore

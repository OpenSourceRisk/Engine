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

/*! \file ored/portfolio/optiondata.hpp
    \brief trade option data model and serialization
    \ingroup tradedata
*/

#pragma once

#include <ored/portfolio/optionexercisedata.hpp>
#include <ored/portfolio/optionpaymentdata.hpp>
#include <ored/portfolio/premiumdata.hpp>
#include <ored/portfolio/schedule.hpp>

#include <ql/cashflow.hpp>
#include <ql/time/businessdayconvention.hpp>
#include <ql/time/calendar.hpp>
#include <ql/time/date.hpp>
#include <ql/time/period.hpp>

namespace QuantLib {
class Exercise;
} // namespace QuantLib

namespace ore {
namespace data {

//! Serializable object holding option data
/*!
  \ingroup tradedata
*/
class OptionData : public XMLSerializable {
public:
    //! Default constructor
    OptionData() : payoffAtExpiry_(true), automaticExercise_(false), midCouponExercise_(false) {}
    //! Constructor
    OptionData(string longShort, string callPut, string style, bool payoffAtExpiry, vector<string> exerciseDates,
               string settlement = "Cash", string settlementMethod = std::string(), const PremiumData& premiumData = {},
               vector<double> exerciseFees = vector<Real>(), vector<double> exercisePrices = vector<Real>(),
               string noticePeriod = std::string(), string noticeCalendar = std::string(),
               string noticeConvention = std::string(), const vector<string>& exerciseFeeDates = vector<string>(),
               const vector<string>& exerciseFeeTypes = vector<string>(),
               const vector<string>& exerciseFeeCurrencies = vector<string>(),
               string exerciseFeeSettlementPeriod = std::string(), string exerciseFeeSettlementCalendar = std::string(),
               string exerciseFeeSettlementConvention = std::string(), string payoffType = std::string(),
               string payoffType2 = std::string(),
               const QuantLib::ext::optional<bool>& automaticExercise = QuantLib::ext::nullopt,
               const QuantLib::ext::optional<OptionExerciseData>& exerciseData = QuantLib::ext::nullopt,
               const QuantLib::ext::optional<OptionPaymentData>& paymentData = QuantLib::ext::nullopt,
               const bool midCouponExercise = false, const std::string& cashSettlementCurrency = std::string(),
               const std::string& cashSettlementFxIndex = std::string(),
               const std::string& cashSettlementFixingDate = std::string())
        : longShort_(longShort), callPut_(callPut), payoffType_(payoffType), payoffType2_(payoffType2), style_(style),
          payoffAtExpiry_(payoffAtExpiry), exerciseDates_(exerciseDates), noticePeriod_(noticePeriod),
          noticeCalendar_(noticeCalendar), noticeConvention_(noticeConvention), settlement_(settlement),
          settlementMethod_(settlementMethod), premiumData_(premiumData), exerciseFees_(exerciseFees),
          exerciseFeeDates_(exerciseFeeDates), exerciseFeeTypes_(exerciseFeeTypes),
          exerciseFeeCurrencies_(exerciseFeeCurrencies), exerciseFeeSettlementPeriod_(exerciseFeeSettlementPeriod),
          exerciseFeeSettlementCalendar_(exerciseFeeSettlementCalendar),
          exerciseFeeSettlementConvention_(exerciseFeeSettlementConvention), exercisePrices_(exercisePrices),
          automaticExercise_(automaticExercise), exerciseData_(exerciseData), paymentData_(paymentData),
          midCouponExercise_(midCouponExercise), cashSettlementCurrency_(cashSettlementCurrency),
          cashSettlementFxIndex_(cashSettlementFxIndex), cashSettlementFixingDate_(cashSettlementFixingDate) {}

    //! \name Inspectors
    //@{
    const string& longShort() const { return longShort_; }
    const string& callPut() const { return callPut_; }
    const string& payoffType() const { return payoffType_; }
    const string& payoffType2() const { return payoffType2_; }
    const string& style() const { return style_; }
    const bool& payoffAtExpiry() const { return payoffAtExpiry_; }
    const vector<string>& exerciseDates() const { return exerciseDates_; }
    const ScheduleData& exerciseDatesSchedule() const { return exerciseDatesSchedule_; }
    const string& noticePeriod() const { return noticePeriod_; }
    const string& noticeCalendar() const { return noticeCalendar_; }
    const string& noticeConvention() const { return noticeConvention_; }
    const string& settlement() const { return settlement_; }
    const string& settlementMethod() const { return settlementMethod_; }
    const PremiumData& premiumData() const { return premiumData_; }
    const vector<double>& exerciseFees() const { return exerciseFees_; }
    const vector<string>& exerciseFeeDates() const { return exerciseFeeDates_; }
    const vector<string>& exerciseFeeTypes() const { return exerciseFeeTypes_; }
    const vector<string>& exerciseFeeCurrencies() const { return exerciseFeeCurrencies_; }
    const string& exerciseFeeSettlementPeriod() const { return exerciseFeeSettlementPeriod_; }
    const string& exerciseFeeSettlementCalendar() const { return exerciseFeeSettlementCalendar_; }
    const string& exerciseFeeSettlementConvention() const { return exerciseFeeSettlementConvention_; }
    const vector<double>& exercisePrices() const { return exercisePrices_; }
    QuantLib::ext::optional<bool> automaticExercise() const { return automaticExercise_; }
    const QuantLib::ext::optional<OptionExerciseData>& exerciseData() const { return exerciseData_; }
    const QuantLib::ext::optional<OptionPaymentData>& paymentData() const { return paymentData_; }
    const bool midCouponExercise() const { return midCouponExercise_; }
    const string& cashSettlementCurrency() const { return cashSettlementCurrency_; }
    const string& cashSettlementFxIndex() const { return cashSettlementFxIndex_; }
    const string& cashSettlementFixingDate() const { return cashSettlementFixingDate_; }
    //@}

    //! \name Setters
    //@{
    void setExerciseDates(const std::vector<std::string>& exerciseDates) { exerciseDates_ = exerciseDates; }
    void setExerciseDates(const ScheduleData& exerciseDatesSchedule) { exerciseDatesSchedule_ = exerciseDatesSchedule; }
    void setExerciseFees(const vector<double>& exerciseFees) { exerciseFees_ = exerciseFees; }
    void setExerciseFeeTypes(const vector<string>& exerciseFeeTypes) { exerciseFeeTypes_ = exerciseFeeTypes; }
    void setExerciseFeeDates(const vector<string>& exerciseFeeDates) { exerciseFeeDates_ = exerciseFeeDates; }
    void setExerciseFeeCurrencies(const vector<string>& exerciseFeeCurrencies) { exerciseFeeCurrencies_ = exerciseFeeCurrencies; }
    void setAutomaticExercise(bool automaticExercise) { automaticExercise_ = automaticExercise; }
    void setPaymentData(const OptionPaymentData& paymentData) { paymentData_ = paymentData; }
    void setCallPut(const string& callPut) { callPut_ = callPut; }
    void setLongShort(const std::string& longShort) { longShort_ = longShort; }
    void setStyle(const std::string& style) { style_ = style; }
    void setPayoffAtExpiry(const bool payoffAtExpiry) { payoffAtExpiry_ = payoffAtExpiry; }
    void setNoticePeriod(const std::string& noticePeriod) { noticePeriod_ = noticePeriod; }
    void setSettlement(const std::string& settlement) { settlement_ = settlement; }
    void setCashSettlementCurrency(const std::string& cashSettlementCurrency) {
        cashSettlementCurrency_ = cashSettlementCurrency;
    }
    void setCashSettlementFxIndex(const std::string& cashSettlementFxIndex) {
        cashSettlementFxIndex_ = cashSettlementFxIndex;
    }
    void setCashSettlementFixingDate(const std::string& cashSettlementFixingDate) {
        cashSettlementFixingDate_ = cashSettlementFixingDate;
    }
    //@}

    //! \name Serialisation
    //@{
    virtual void fromXML(XMLNode* node) override;
    virtual XMLNode* toXML(XMLDocument& doc) const override;
    //@}

    //! Automatic exercise assumed false if not explicitly provided.
    bool isAutomaticExercise() const { return automaticExercise_ ? *automaticExercise_ : false; }

private:
    string longShort_;    // long or short
    string callPut_;      // call or put
    string payoffType_;   // Accumulator, Decumulator, TargetExact, TargetFull, TargetTruncated, Asian, AveragePrice ...
    string payoffType2_;  // Geometric, Arithmetic
    string style_;        // European, Bermudan, American
    bool payoffAtExpiry_; // Y or N
    ScheduleData exerciseDatesSchedule_;
    vector<string> exerciseDates_;
    string noticePeriod_;
    string noticeCalendar_;
    string noticeConvention_;
    string settlement_;       // Cash or Physical, default Cash.
    string settlementMethod_; // QuantLib::Settlement::Method, default empty
    PremiumData premiumData_;
    vector<double> exerciseFees_;
    vector<string> exerciseFeeDates_;
    vector<string> exerciseFeeTypes_;
    vector<string> exerciseFeeCurrencies_;
    string exerciseFeeSettlementPeriod_;
    string exerciseFeeSettlementCalendar_;
    string exerciseFeeSettlementConvention_;
    vector<double> exercisePrices_;
    QuantLib::ext::optional<bool> automaticExercise_;
    QuantLib::ext::optional<OptionExerciseData> exerciseData_;
    QuantLib::ext::optional<OptionPaymentData> paymentData_;
    bool midCouponExercise_;
    string cashSettlementCurrency_;
    string cashSettlementFxIndex_; 
    string cashSettlementFixingDate_; 
};

//! Calculate an option payment date from optional payment data.
QuantLib::Date calculateOptionPaymentDate(const QuantLib::Date& expiryDate,
                                          const QuantLib::ext::optional<OptionPaymentData>& paymentData,
                                          const std::string& tradeId, const std::string& tradeType);

// Helper class to build an exercise instance for Bermudan swaptions and related instruments from given option data.

class ExerciseBuilder {
public:
    /*! TODO removeNoticeDatesAfterLastAccrualStart is only there for backwards compatibility, we should remove it at
       some point and handle such notice dates in the callling code as appropriate. If the exercise style is American
       the flag is set to false always internally. */
    ExerciseBuilder(const OptionData& optionData, const std::vector<QuantLib::Leg>& legs,
                    const std::vector<std::string>& legCurrencies = {},
                    bool removeNoticeDatesAfterLastAccrualStart = true);

    // null if exercsied or no alive exercise dates
    QuantLib::ext::shared_ptr<QuantLib::Exercise> exercise() const { return exercise_; }
    // exercise dates associated to alive notice dates, for American style -> only start, end exercise date
    const std::vector<QuantLib::Date>& exerciseDates() const { return exerciseDates_; }
    /* alive notice dates (w.r.t. global eval date), for American style -> only start, end notice date */
    const std::vector<QuantLib::Date>& noticeDates() const { return noticeDates_; }
    // alive (cash) settlement dates
    const std::vector<QuantLib::Date>& settlementDates() const { return settlementDates_; }
    // true if exercised
    bool isExercised() const { return isExercised_; }
    // only for exercised option: The applicable exercise date
    const QuantLib::Date& exerciseDate() const { return exerciseDate_; }
    // only for exercised options: cash settlement amount or null
    const QuantLib::ext::shared_ptr<QuantLib::CashFlow>& cashSettlement() const { return cashSettlement_; }
    const std::string& cashSettlementCurrency() const { return cashSettlementCurrency_; }
    // only for exercised options: exercise fee amount or null
    std::vector<std::pair<QuantLib::ext::shared_ptr<QuantLib::CashFlow>, std::string>> feeSettlement() const {
        return feeSettlement_;
    }

    const QuantLib::Period& noticePeriod() const { return noticePeriod_; }
    const QuantLib::Calendar& noticeCalendar() const { return noticeCalendar_; }
    const QuantLib::BusinessDayConvention& noticeConvention() const { return noticeConvention_; }
    const QuantLib::Period& settlementLag() const { return settlementLag_; }
    const QuantLib::Calendar& settlementCalendar() const { return settlementCalendar_; }
    const QuantLib::BusinessDayConvention& settlementConvention() const { return settlementConvention_; }

private:
    QuantLib::ext::shared_ptr<QuantLib::Exercise> exercise_;

    std::vector<QuantLib::Date> exerciseDates_;
    std::vector<QuantLib::Date> noticeDates_;
    std::vector<QuantLib::Date> settlementDates_;
    QuantLib::Period noticePeriod_;
    QuantLib::Calendar noticeCalendar_;
    QuantLib::BusinessDayConvention noticeConvention_;
    QuantLib::Period settlementLag_ = 0 * QuantLib::Days;
    QuantLib::Calendar settlementCalendar_ = QuantLib::NullCalendar();
    QuantLib::BusinessDayConvention settlementConvention_ = QuantLib::Following;

    bool isExercised_ = false;
    QuantLib::Date exerciseDate_;
    QuantLib::ext::shared_ptr<QuantLib::CashFlow> cashSettlement_;
    std::string cashSettlementCurrency_;
    std::vector<std::pair<QuantLib::ext::shared_ptr<QuantLib::CashFlow>, std::string>> feeSettlement_;

    // index in all exercise date vector if exercised
    Size exerciseDateIndex_ = QuantLib::Null<QuantLib::Size>();
};

} // namespace data
} // namespace ore

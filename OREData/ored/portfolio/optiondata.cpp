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

#include <ored/utilities/currencyparser.hpp>
#include <ored/portfolio/optiondata.hpp>

#include <ored/portfolio/legdata.hpp>
#include <ored/portfolio/structuredtradewarning.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <ql/currency.hpp>
#include <ql/exercise.hpp>
#include <ql/errors.hpp>
#include <qle/instruments/rebatedexercise.hpp>

#include <rapidxml.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

Date calculateOptionPaymentDate(const Date& expiryDate, const QuantLib::ext::optional<OptionPaymentData>& paymentData,
                                const std::string& tradeId, const std::string& tradeType) {
    Date paymentDate = expiryDate;
    if (paymentData) {
        if (paymentData->rulesBased()) {
            const Calendar& calendar = paymentData->calendar();
            QL_REQUIRE(calendar != Calendar(), "Need a non-empty calendar for rules based payment date.");
            paymentDate = calendar.advance(expiryDate, paymentData->lag(), Days, paymentData->convention());
        } else {
            const std::vector<Date>& dates = paymentData->dates();
            QL_REQUIRE(!dates.empty(), "Need at least one payment date.");
            if (dates.size() > 1)
                StructuredTradeWarningMessage(tradeId, tradeType, "Trade build",
                                              "Found more than 1 payment date. The first one will be used.")
                    .log();
            paymentDate = dates.front();
        }
        QL_REQUIRE(paymentDate >= expiryDate, "Payment date must be greater than or equal to expiry date.");
    }
    return paymentDate;
}

void OptionData::fromXML(XMLNode* node) {
    XMLUtils::checkNode(node, "OptionData");
    longShort_ = XMLUtils::getChildValue(node, "LongShort", true);
    callPut_ = XMLUtils::getChildValue(node, "OptionType", false);
    payoffType_ = XMLUtils::getChildValue(node, "PayoffType", false);
    payoffType2_ = XMLUtils::getChildValue(node, "PayoffType2", false);
    style_ = XMLUtils::getChildValue(node, "Style", false);
    noticePeriod_ = XMLUtils::getChildValue(node, "NoticePeriod", false);
    noticeCalendar_ = XMLUtils::getChildValue(node, "NoticeCalendar", false);
    noticeConvention_ = XMLUtils::getChildValue(node, "NoticeConvention", false);
    settlement_ = XMLUtils::getChildValue(node, "Settlement", false);
    settlementMethod_ = XMLUtils::getChildValue(node, "SettlementMethod", false);
    payoffAtExpiry_ = XMLUtils::getChildValueAsBool(node, "PayOffAtExpiry", false, true);
    premiumData_.fromXML(node);
    exerciseFeeTypes_.clear();
    exerciseFeeCurrencies_.clear();
    exerciseFeeDates_.clear();
    vector<std::reference_wrapper<vector<string>>> attrs;
    attrs.push_back(exerciseFeeTypes_);
    attrs.push_back(exerciseFeeDates_);
    attrs.push_back(exerciseFeeCurrencies_);
    exerciseFees_ = XMLUtils::getChildrenValuesWithAttributes<Real>(
        node, "ExerciseFees", "ExerciseFee", {"type", "startDate", "currency"}, attrs, &parseReal);
    exerciseFeeSettlementPeriod_ = XMLUtils::getChildValue(node, "ExerciseFeeSettlementPeriod", false);
    exerciseFeeSettlementCalendar_ = XMLUtils::getChildValue(node, "ExerciseFeeSettlementCalendar", false);
    exerciseFeeSettlementConvention_ = XMLUtils::getChildValue(node, "ExerciseFeeSettlementConvention", false);
    exercisePrices_ = XMLUtils::getChildrenValuesAsDoubles(node, "ExercisePrices", "ExercisePrice", false);

    XMLNode* exDatesNode = XMLUtils::getChildNode(node, "ExerciseDates");
    XMLNode* exScheduleNode = XMLUtils::getChildNode(node, "ExerciseSchedule");
    QL_REQUIRE(!(exDatesNode && exScheduleNode),
               "Cannot specify both ExerciseDates and ExerciseSchedule. Only one must be used.");
    if (exDatesNode) {
        exerciseDates_ = XMLUtils::getChildrenValues(node, "ExerciseDates", "ExerciseDate");
    }
    if (exScheduleNode) {
        exerciseDatesSchedule_.fromXML(exScheduleNode);
    }

#ifdef QL_HIGH_RESOLUTION_DATE
    expiryCutTime_.clear();
    tradeId_.clear();
    tradeType_.clear();
    expiryDayWarned_ = false;
    XMLNode* trade = node->parent();
    while (trade && XMLUtils::getNodeName(trade) != "Trade" && XMLUtils::getNodeName(trade) != "SubTrade")
        trade = trade->parent();
    if (trade) {
        tradeId_ = XMLUtils::getAttribute(trade, "id");
        tradeType_ = XMLUtils::getAnyChildValue(trade, {"TradeType", "SubTradeType"}, false);
        if (XMLNode* envelope = XMLUtils::getChildNode(trade, "Envelope"))
            if (XMLNode* additionalFields = XMLUtils::getChildNode(envelope, "AdditionalFields"))
                expiryCutTime_ = XMLUtils::getChildValue(additionalFields, "ExpiryCutTime", false);
    }
    if (!expiryCutTime_.empty()) {
        try {
            parseDate("2000-01-01T" + expiryCutTime_);
        } catch (const std::exception& e) {
            QL_FAIL("invalid Envelope/AdditionalFields/ExpiryCutTime \"" << expiryCutTime_
                                                                         << "\": " << e.what());
        }
        QL_REQUIRE(!exScheduleNode, "Envelope/AdditionalFields/ExpiryCutTime requires ExerciseDates, it cannot be "
                                    "combined with an ExerciseSchedule");
        for (const auto& d : exerciseDates_)
            QL_REQUIRE(d.find('T') == string::npos, "Envelope/AdditionalFields/ExpiryCutTime cannot be combined with "
                                                    "the time of day in ExerciseDate \""
                                                        << d << "\"");
    }
#endif

    automaticExercise_ = QuantLib::ext::nullopt;
    if (XMLNode* n = XMLUtils::getChildNode(node, "AutomaticExercise"))
        automaticExercise_ = parseBool(XMLUtils::getNodeValue(n));

    exerciseData_ = QuantLib::ext::nullopt;
    if (XMLNode* n = XMLUtils::getChildNode(node, "ExerciseData")) {
        exerciseData_ = OptionExerciseData();
        exerciseData_->fromXML(n);
    }

    paymentData_ = QuantLib::ext::nullopt;
    if (XMLNode* n = XMLUtils::getChildNode(node, "PaymentData")) {
        paymentData_ = OptionPaymentData();
        paymentData_->fromXML(n);
    }

    midCouponExercise_ =
        parseBool(XMLUtils::getChildValue(node, "MidCouponExercise", false, style_ == "American" ? "true" : "false"));

    if (XMLNode* settlementDataNode = XMLUtils::getChildNode(node, "SettlementData")) {
        cashSettlementCurrency_ = XMLUtils::getChildValue(settlementDataNode, "PayCurrency", true);
        cashSettlementFxIndex_ = XMLUtils::getChildValue(settlementDataNode, "FXIndex", true);
        cashSettlementFixingDate_ = XMLUtils::getChildValue(settlementDataNode, "FixingDate", false);
    }
}

vector<string> OptionData::exerciseDates() const {
#ifdef QL_HIGH_RESOLUTION_DATE
    const Date eval = Settings::instance().evaluationDate();
    const Date evalDay(eval.dayOfMonth(), eval.month(), eval.year());
    vector<string> resolved;
    resolved.reserve(exerciseDates_.size());
    for (const auto& d : exerciseDates_) {
        if (d.find('T') != string::npos) {
            resolved.push_back(d);
        } else if (!expiryCutTime_.empty()) {
            resolved.push_back(d + "T" + expiryCutTime_);
        } else if (parseDate(d) == evalDay) {
            if (!expiryDayWarned_) {
                StructuredTradeWarningMessage(tradeId_, tradeType_, "Expiry cut time missing",
                                              "ExerciseDate " + d +
                                                  " is the evaluation date and Envelope/AdditionalFields/"
                                                  "ExpiryCutTime is not set, using 23:59:59 UTC")
                    .log();
                expiryDayWarned_ = true;
            }
            resolved.push_back(d + "T23:59:59Z");
        } else {
            resolved.push_back(d);
        }
    }
    return resolved;
#else
    return exerciseDates_;
#endif
}

XMLNode* OptionData::toXML(XMLDocument& doc) const {
    XMLNode* node = doc.allocNode("OptionData");
    XMLUtils::addChild(doc, node, "LongShort", longShort_);
    if (callPut_ != "")
        XMLUtils::addChild(doc, node, "OptionType", callPut_);
    if (payoffType_ != "")
        XMLUtils::addChild(doc, node, "PayoffType", payoffType_);
    if (payoffType2_ != "")
        XMLUtils::addChild(doc, node, "PayoffType2", payoffType2_);
    if (style_ != "")
        XMLUtils::addChild(doc, node, "Style", style_);
    XMLUtils::addChild(doc, node, "NoticePeriod", noticePeriod_);
    if (noticeCalendar_ != "")
        XMLUtils::addChild(doc, node, "NoticeCalendar", noticeCalendar_);
    if (noticeConvention_ != "")
        XMLUtils::addChild(doc, node, "NoticeConvention", noticeConvention_);
    if (settlement_ != "")
        XMLUtils::addChild(doc, node, "Settlement", settlement_);
    if (settlementMethod_ != "")
        XMLUtils::addChild(doc, node, "SettlementMethod", settlementMethod_);
    XMLUtils::addChild(doc, node, "PayOffAtExpiry", payoffAtExpiry_);
    XMLUtils::appendNode(node, premiumData_.toXML(doc));
    XMLUtils::addChildrenWithOptionalAttributes(doc, node, "ExerciseFees", "ExerciseFee", exerciseFees_,
                                                {"type", "startDate", "currency"},
                                                {exerciseFeeTypes_, exerciseFeeDates_, exerciseFeeCurrencies_});
    if (exerciseFeeSettlementPeriod_ != "")
        XMLUtils::addChild(doc, node, "ExerciseFeeSettlementPeriod", exerciseFeeSettlementPeriod_);
    if (exerciseFeeSettlementCalendar_ != "")
        XMLUtils::addChild(doc, node, "ExerciseFeeSettlementCalendar", exerciseFeeSettlementCalendar_);
    if (exerciseFeeSettlementConvention_ != "")
        XMLUtils::addChild(doc, node, "ExerciseFeeSettlementConvention", exerciseFeeSettlementConvention_);
    XMLUtils::addChildren(doc, node, "ExercisePrices", "ExercisePrice", exercisePrices_);

    if (exerciseDatesSchedule_.hasData()) {
        XMLNode* scheduleDataNode = exerciseDatesSchedule_.toXML(doc);
        XMLUtils::setNodeName(doc, scheduleDataNode, "ExerciseSchedule");
        XMLUtils::appendNode(node, scheduleDataNode);
    } else {
        XMLUtils::addChildren(doc, node, "ExerciseDates", "ExerciseDate", exerciseDates_);
    }

    if (automaticExercise_)
        XMLUtils::addChild(doc, node, "AutomaticExercise", *automaticExercise_);

    if (exerciseData_) {
        XMLUtils::appendNode(node, exerciseData_->toXML(doc));
    }

    if (paymentData_) {
        XMLUtils::appendNode(node, paymentData_->toXML(doc));
    }

    if ((style_ == "American" && !midCouponExercise_) || (style_ != "American" && midCouponExercise_)) {
        XMLUtils::addChild(doc, node, "MidCouponExercise", midCouponExercise_);
    }

    if (!cashSettlementCurrency_.empty() || !cashSettlementFxIndex_.empty() || !cashSettlementFixingDate_.empty()) {
        XMLNode* settlementDataNode = XMLUtils::addChild(doc, node, "SettlementData");
        XMLUtils::addChild(doc, settlementDataNode, "PayCurrency", cashSettlementCurrency_);
        XMLUtils::addChild(doc, settlementDataNode, "FXIndex", cashSettlementFxIndex_);
        if (!cashSettlementFixingDate_.empty()) {
            XMLUtils::addChild(doc, settlementDataNode, "FixingDate", cashSettlementFixingDate_);
        }
    }

    return node;
}

ExerciseBuilder::ExerciseBuilder(const OptionData& optionData, const std::vector<Leg>& legs,
                                 const std::vector<std::string>& legCurrencies,
                                 bool removeNoticeDatesAfterLastAccrualStart) {

    QL_REQUIRE(legCurrencies.empty() || legCurrencies.size() == legs.size(),
               "ExerciseBuilder: legCurrencies size (" << legCurrencies.size() << ") must match legs size ("
                                                       << legs.size() << ")");

    // never remove notice dates if mid coupon exercise is active

    if (optionData.midCouponExercise())
        removeNoticeDatesAfterLastAccrualStart = false;

    // only keep a) future exercise dates and b) exercise dates that exercise into a whole
    // accrual period of the underlying; TODO handle exercises into broken periods?

    // determine last accrual start date present in the underlying legs

    Date lastAccrualStartDate = Date::minDate();
    for (auto const& l : legs) {
        for (auto const& c : l) {
            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(c))
                lastAccrualStartDate = std::max(lastAccrualStartDate, cpn->accrualStartDate());
        }
    }

    // get notice period, calendar, bdc

    noticePeriod_ = optionData.noticePeriod().empty() ? 0 * Days : parsePeriod(optionData.noticePeriod());
    noticeCalendar_ = optionData.noticeCalendar().empty() ? NullCalendar() : parseCalendar(optionData.noticeCalendar());
    noticeConvention_ =
        optionData.noticeConvention().empty() ? Unadjusted : parseBusinessDayConvention(optionData.noticeConvention());

    // build vector of sorted exercise dates

    std::vector<QuantLib::Date> sortedExerciseDates;
    if (optionData.exerciseDatesSchedule().hasData()) {
        Schedule schedule = makeSchedule(optionData.exerciseDatesSchedule());
        sortedExerciseDates = schedule.dates();
    } else {
        // For backward compatibility
        for (auto const& d : optionData.exerciseDates())
            sortedExerciseDates.push_back(parseDate(d));
    }
    std::sort(sortedExerciseDates.begin(), sortedExerciseDates.end());

    // build vector of sorted settlement dates
    const ext::optional<OptionPaymentData>& opd = optionData.paymentData();
    std::vector<QuantLib::Date> sortedSettlementDates;
    if (opd) {
        if (opd->rulesBased()) {
            const Calendar& cal = opd->calendar();
            QL_REQUIRE(cal != Calendar(), "Need a non-empty calendar for rules based payment date.");
            for (Size i = 0; i < sortedExerciseDates.size(); ++i)
                sortedSettlementDates.push_back(
                    cal.advance(sortedExerciseDates[i], opd->lag(), Days, opd->convention()));
        } else {
            sortedSettlementDates = opd->dates();
        }
    } else
        sortedSettlementDates = sortedExerciseDates;

    // check that we have exactly two exercise dates for american style

    QL_REQUIRE(optionData.style() != "American" || sortedExerciseDates.size() == 2,
               "ExerciseBuilder: expected 2 exercise dates for style 'American', got " << sortedExerciseDates.size());

    // build vector of alive exercise dates and corresponding notice dates

    std::vector<bool> isExerciseDateAlive(sortedExerciseDates.size(), false);

    Date today = Settings::instance().evaluationDate();

    for (Size i = 0; i < sortedExerciseDates.size(); i++) {
        Date noticeDate = noticeCalendar_.advance(sortedExerciseDates[i], -noticePeriod_, noticeConvention_);
        // keep two alive notice dates always for american style exercise
        if (optionData.style() == "American" && i == 0) {
            noticeDate = std::max(today + 1, noticeDate);
            sortedExerciseDates[0] = std::max(today + 1, sortedExerciseDates[0]);
        }
        if (noticeDate > today && (noticeDate <= lastAccrualStartDate || !removeNoticeDatesAfterLastAccrualStart)) {
            isExerciseDateAlive[i] = true;
            noticeDates_.push_back(noticeDate);
            exerciseDates_.push_back(sortedExerciseDates[i]);
            settlementDates_.push_back(sortedSettlementDates[i]);
            DLOG("Got notice date " << QuantLib::io::iso_date(noticeDate) << " using notice period " << noticePeriod_
                                    << ", convention " << noticeConvention_ << ", calendar " << noticeCalendar_.name()
                                    << " from exercise date " << exerciseDates_.back());
        }
        if (noticeDate > lastAccrualStartDate && removeNoticeDatesAfterLastAccrualStart)
            WLOG("Remove notice date " << ore::data::to_string(noticeDate) << " (exercise date "
                                       << sortedExerciseDates[i] << ") after last accrual start date "
                                       << ore ::data::to_string(lastAccrualStartDate));
    }

    // build exercise instance if we have alive notice dates

    if (!noticeDates_.empty()) {
        if (optionData.style() == "European") {
            QL_REQUIRE(exerciseDates_.size() == 1, "Got 'European' option style, but "
                                                       << exerciseDates_.size()
                                                       << " exercise dates. Should the style be 'Bermudan'?");
            exercise_ = QuantLib::ext::make_shared<EuropeanExercise>(noticeDates_.back());
        } else if (optionData.style() == "Bermudan" || optionData.style().empty()) {
            // Note: empty exercise style defaults to Bermudan for backwards compatibility
            exercise_ = QuantLib::ext::make_shared<BermudanExercise>(noticeDates_);
        } else if (optionData.style() == "American") {
            QL_REQUIRE(noticeDates_.size() == 2, "ExerciseBuilder: internal error, style is american but got "
                                                     << noticeDates_.size() << " notice dates, expected 2.");
            exercise_ = QuantLib::ext::make_shared<AmericanExercise>(noticeDates_.front(), noticeDates_.back(),
                                                                     optionData.payoffAtExpiry());
        } else {
            QL_FAIL("ExerciseBuilder: style '"
                    << optionData.style() << "' not recognized. Expected one of 'European', 'Bermudan', 'American'");
        }
    }

    // check if the exercise right was executed and if so set cash settlement amount

    if (optionData.exerciseData()) {
        Date d = optionData.exerciseData()->date();
        Real p = optionData.exerciseData()->price();
        auto nextDate = std::lower_bound(sortedExerciseDates.begin(), sortedExerciseDates.end(), d);
        if (nextDate != sortedExerciseDates.end()) {
            isExercised_ = true;
            exerciseDateIndex_ = std::distance(sortedExerciseDates.begin(), nextDate);
            // Note: we set the exercise date to the notification date here
            exerciseDate_ = optionData.style() == "American" ? d : *nextDate;
            DLOG("Option is exercised, exercise date = " << exerciseDate_);
            if (optionData.settlement() == "Cash") {
                Date cashSettlementDate = d; // default to exercise date
                if (optionData.paymentData()) {
                    if (optionData.paymentData()->rulesBased()) {
                        cashSettlementDate = optionData.paymentData()->calendar().advance(
                            d, optionData.paymentData()->lag(), Days, optionData.paymentData()->convention());
                    } else {
                        auto const& dates = optionData.paymentData()->dates();
                        auto nextDate = std::lower_bound(dates.begin(), dates.end(), d);
                        if (nextDate != dates.end())
                            cashSettlementDate = *nextDate;
                    }
                }
                if (p != Null<Real>())
                    cashSettlement_ = QuantLib::ext::make_shared<QuantLib::SimpleCashFlow>(p, cashSettlementDate);
                cashSettlementCurrency_ = optionData.cashSettlementCurrency();
                DLOG("Option is cash settled, amount " << p << " paid on " << cashSettlementDate);
            }
        }
    }

    // build fee and rebated exercise instance, if any fees are present

    if (!optionData.exerciseFees().empty()) {

        QL_REQUIRE(optionData.style() != "American" || optionData.exerciseFees().size() == 1,
                   "ExerciseBuilder: for style 'American' at most one exercise fee is allowed");

        // build an exercise date "schedule" by adding the maximum possible date at the end

        std::vector<Date> exDatesPlusInf(sortedExerciseDates);
        exDatesPlusInf.push_back(Date::maxDate());

        // build rebates by currency

        std::map<std::string, std::tuple<vector<double>, vector<string>, vector<string>>> rebateData;

        std::vector<std::string> rebateCurrencies;
        std::vector<std::vector<double>> rebateAmounts(exDatesPlusInf.size() - 1);
        std::vector<std::vector<std::string>> rebateTypes(exDatesPlusInf.size() - 1);

        for (Size i = 0; i < optionData.exerciseFees().size(); ++i) {
            std::get<0>(rebateData[optionData.exerciseFeeCurrencies()[i]]).push_back(optionData.exerciseFees()[i]);
            std::get<1>(rebateData[optionData.exerciseFeeCurrencies()[i]]).push_back(optionData.exerciseFeeDates()[i]);
            std::get<2>(rebateData[optionData.exerciseFeeCurrencies()[i]]).push_back(optionData.exerciseFeeTypes()[i]);
        }

        for (auto const& [ccy, data] : rebateData) {
            auto const& [amounts, dates, types] = data;
            rebateCurrencies.push_back(ccy);
            {
                auto tmp = buildScheduledVectorNormalised(amounts, dates, exDatesPlusInf, 0.0);
                for (Size i = 0; i < exDatesPlusInf.size() - 1; ++i)
                    rebateAmounts[i].push_back(tmp[i]);
            }
            {
                auto tmp = buildScheduledVectorNormalised(types, dates, exDatesPlusInf, std::string("Absolute"));
                for (Size i = 0; i < exDatesPlusInf.size() - 1; ++i)
                    rebateTypes[i].push_back(tmp[i]);
            }
        }

        // flip the sign of the fee to get a rebate

        for (auto& r : rebateAmounts)
            for (auto& a : r)
                a = -a;

        // convert relative to absolute fees if required

        for (Size i = 0; i < rebateCurrencies.size(); ++i) {

            for (Size j = 0; j < rebateAmounts.size(); ++j) {

                // default to Absolute

                if (rebateTypes[j][i].empty())
                    rebateTypes[j][i] = "Absolute";

                if (rebateTypes[j][i] == "Percentage") {

                    // get next coupon after exercise to determine relevant notional

                    std::set<std::pair<Date, Real>> notionals;
                    Size counter = 0;
                    for (auto const& l : legs) {
                        // search for first leg with matching currency
                        if (!rebateCurrencies[i].empty() && !legCurrencies[counter].empty() &&
                            legCurrencies[counter] != rebateCurrencies[i])
                            continue;
                        for (auto const& c : l) {
                            if (auto cpn = QuantLib::ext::dynamic_pointer_cast<Coupon>(c)) {
                                if (cpn->accrualStartDate() >= sortedExerciseDates[j])
                                    notionals.insert(std::make_pair(cpn->accrualStartDate(), cpn->nominal()));
                            }
                        }
                        ++counter;
                    }

                    if (notionals.empty())
                        rebateAmounts[j][i] = 0.0; // notional is zero
                    else {
                        Real feeNotional = notionals.begin()->second;
                        DLOG("Convert percentage rebate "
                             << rebateAmounts[j][i] << " to absolute rebate " << rebateAmounts[j][i] * feeNotional
                             << " using nominal " << feeNotional << " for exercise date "
                             << QuantLib::io::iso_date(sortedExerciseDates[j]) << " and currency "
                             << rebateCurrencies[i]);
                        rebateAmounts[j][i] *= feeNotional; // multiply percentage fee by relevant notional
                    }

                } else {
                    QL_REQUIRE(rebateTypes[j][i] == "Absolute", "fee type must be Absolute or Relative");
                }
            }
        }

        // set fee settlement conventions

        Period feeSettlPeriod = optionData.exerciseFeeSettlementPeriod().empty()
                                    ? 0 * Days
                                    : parsePeriod(optionData.exerciseFeeSettlementPeriod());

        Calendar feeSettlCal = optionData.exerciseFeeSettlementCalendar().empty()
                                   ? NullCalendar()
                                   : parseCalendar(optionData.exerciseFeeSettlementCalendar());

        BusinessDayConvention feeSettlBdc =
            optionData.exerciseFeeSettlementConvention().empty()
                ? Unadjusted
                : parseBusinessDayConvention(optionData.exerciseFeeSettlementConvention());

        // set fee settlement amount if option is exercised

        if (isExercised_) {
            for (Size i = 0; i < rebateCurrencies.size(); ++i) {
                feeSettlement_.push_back(
                    std::make_pair(QuantLib::ext::make_shared<QuantLib::SimpleCashFlow>(
                                       -rebateAmounts[exerciseDateIndex_][i],
                                       feeSettlCal.advance(exerciseDate_, feeSettlPeriod, feeSettlBdc)),
                                   rebateCurrencies[i]));
                DLOG("Settlement fee for exercised option is " << feeSettlement_.back().first->amount() << " paid on "
                                                               << feeSettlement_.back().first->date() << " in currency "
                                                               << (rebateCurrencies[i]));
            }
        }

        // update exercise instance with rebate information

        if (exercise_ != nullptr) {
            vector<vector<double>> rebates;
            for (Size i = 0; i < sortedExerciseDates.size(); ++i) {
                if (isExerciseDateAlive[i]) {
                    rebates.push_back({});
                    for (Size j = 0; j < rebateCurrencies.size(); ++j) {
                        rebates.back().push_back(rebateAmounts[i][j]);
                    }
                }
            }

            std::vector<Currency> rebateCcys;
            std::for_each(rebateCurrencies.begin(), rebateCurrencies.end(), [&rebateCcys](const std::string& s) {
                rebateCcys.push_back(s.empty() ? Currency() : parseCurrency(s));
            });

            // log rebates
            for (Size i = 0; i < rebates.size(); ++i) {
                for (Size j = 0; j < rebates[i].size(); ++j) {
                    DLOG("got rebate " << rebates[i][j] << " " << rebateCcys[j] << " @" << exercise_->dates()[i]);
                }
            }

            if (optionData.style() == "American") {
                // Note: we compute the settl date relative to notification, not exercise here
                exercise_ = QuantLib::ext::make_shared<QuantExt::RebatedExercise>(
                    *exercise_, exercise_->dates(), std::vector<std::vector<Real>>{rebates.front()}, rebateCcys,
                    feeSettlPeriod, feeSettlCal, feeSettlBdc);
            } else {
                exercise_ = QuantLib::ext::make_shared<QuantExt::RebatedExercise>(
                    *exercise_, exerciseDates_, rebates, rebateCcys, feeSettlPeriod, feeSettlCal, feeSettlBdc);
            }
        }
    } // if exercise fees are given
} // ExerciseBuilder()

} // namespace data
} // namespace ore

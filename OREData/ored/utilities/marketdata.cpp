/*
 Copyright (C) 2020 Quaternion Risk Management Ltd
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
#include <ored/configuration/conventions.hpp>
#include <qle/termstructures/creditcurve.hpp>
#include <qle/termstructures/credit/basecorrelationstructure.hpp>

#include <ored/utilities/conventionsbasedfutureexpiry.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/to_string.hpp>
#include <ored/utilities/indexnametranslator.hpp>
#include <ored/utilities/marketdata.hpp>

#include <ored/portfolio/bondutils.hpp>

#include <qle/indexes/fxindex.hpp>
#include <qle/termstructures/calendarspreadfuturepricetermstructure.hpp>

#include <ql/indexes/iborindex.hpp>
#include <ql/time/imm.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/calendars/canada.hpp>
#include <ql/time/calendars/unitedkingdom.hpp>
#include <ql/time/calendars/germany.hpp>
#include <ql/time/calendars/jointcalendar.hpp>

#include <boost/algorithm/string.hpp>

using QuantLib::DefaultProbabilityTermStructure;
using QuantLib::Handle;
using QuantLib::YieldTermStructure;
using std::string;
using std::tuple;

namespace ore {
namespace data {

const string xccyCurveNamePrefix = "__XCCY__";

string xccyCurveName(const string& ccyCode) { return xccyCurveNamePrefix + "-" + ccyCode; }

Handle<YieldTermStructure> xccyYieldCurve(const QuantLib::ext::shared_ptr<Market>& market, const string& ccyCode,
                                          const string& configuration) {
    bool dummy;
    return xccyYieldCurve(market, ccyCode, dummy, configuration);
}

Handle<YieldTermStructure> xccyYieldCurve(const QuantLib::ext::shared_ptr<Market>& market, const string& ccyCode,
                                          bool& outXccyExists, const string& configuration) {

    Handle<YieldTermStructure> curve;
    string xccyCurve = xccyCurveName(ccyCode);
    outXccyExists = true;
    try {
        curve = market->yieldCurve(xccyCurve, configuration);
    } catch (const Error&) {
        DLOG("Could not link " << ccyCode << " termstructure to cross currency yield curve " << xccyCurve
                               << " so just using " << ccyCode << " discount curve.");
        curve = market->discountCurve(ccyCode, configuration);
        outXccyExists = false;
    }

    return curve;
}

Handle<YieldTermStructure> indexOrYieldCurve(const QuantLib::ext::shared_ptr<Market>& market, const std::string& name,
                                             const std::string& configuration) {
    if (name == "NULLCURVE") {
        return Handle<YieldTermStructure>(
            QuantLib::ext::make_shared<QuantLib::FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
    }
    try {
        return market->iborIndex(name, configuration)->forwardingTermStructure();
    } catch (...) {
    }
    try {
        return market->yieldCurve(name, configuration);
    } catch (...) {
    }
    QL_FAIL("Could not find index or yield curve with name '" << name << "' under configuration '" << configuration
                                                              << "' or default configuration.");
}

std::string indexTrancheSpecificCreditCurveName(const std::string& creditCurveId, const double assumedRecoveryRate){
    std::ostringstream oss;
    oss << "__CDO_" << creditCurveId << "_&_REC_" << std::fixed << std::setprecision(2) << assumedRecoveryRate << "_&_";
    return oss.str();
}

QuantLib::Handle<QuantExt::CreditCurve> indexTrancheSpecificCreditCurve(const QuantLib::ext::shared_ptr<Market>& market,
                                                                        const std::string& creditCurveId,
                                                                        const std::string& configuration,
                                                                        const double assumedRecoveryRate) {
    Handle<QuantExt::CreditCurve> curve;
    std::string name = indexTrancheSpecificCreditCurveName(creditCurveId, assumedRecoveryRate);
    try {
        curve = market->defaultCurve(name, configuration);
    } catch (const std::exception&) {
        DLOG("Could not find index tranche specific credit curve " << name << " so just using "
                               << creditCurveId << " default curve.");
        curve = market->defaultCurve(creditCurveId, configuration);
    }
    return curve;
}

std::string securitySpecificCreditCurveName(const std::string& securityId, const std::string& creditCurveId) {
    auto tmp = "__SECCRCRV_" + StructuredSecurityId(securityId).securityId() + "_&_" + creditCurveId + "_&_";
    return tmp;
}

std::string creditCurveNameFromSecuritySpecificCreditCurveName(const std::string& name) {
    if (boost::starts_with(name, "__SECCRCRV_")) {
        std::size_t pos = name.find("_&_", 11);
        if (pos != std::string::npos) {
            std::size_t pos2 = name.find("_&_", pos + 3);
            if (pos2 != std::string::npos) {
                auto tmp = name.substr(pos + 3, pos2 - (pos + 3));
                return tmp;
            }
        }
    }
    return name;
}

QuantLib::Handle<QuantExt::CreditCurve> securitySpecificCreditCurve(const QuantLib::ext::shared_ptr<Market>& market,
                                                                    const std::string& securityId,
                                                                    const std::string& creditCurveId,
                                                                    const std::string& configuration) {
    Handle<QuantExt::CreditCurve> curve;
    std::string name = securitySpecificCreditCurveName(securityId, creditCurveId);
    try {
        curve = market->defaultCurve(name, configuration);
    } catch (const std::exception&) {
        DLOG("Could not link " << securityId << " to security specific credit curve " << name << " so just using "
                               << creditCurveId << " default curve.");
        curve = market->defaultCurve(creditCurveId, configuration);
    }
    return curve;
}

std::string prettyPrintInternalCurveName(std::string name) {
    std::size_t pos = 0;
    bool found;
    do {
        found = false;
        std::size_t pos2 = name.find("__SECCRCRV_", pos);
        if (pos2 != std::string::npos) {
            std::size_t pos3 = name.find("_&_", pos2);
            if (pos3 != std::string::npos) {
                std::size_t pos4 = name.find("_&_", pos3 + 3);
                if (pos4 != std::string::npos) {
                    name.replace(pos2, pos4 + 3 - pos2,
                                 name.substr(pos2 + 11, pos3 - (pos2 + 11)) + "(" +
                                     name.substr(pos3 + 3, pos4 - (pos3 + 3)) + ")");
                    pos = pos + (pos4 - pos2 - 12);
                    found = true;
                }
            }
        }
        else if(pos2 = name.find("__CDO_", pos); pos != std::string::npos) {
            std::size_t pos3 = name.find("_&_REC_", pos2);
            if (pos3 != std::string::npos) {
                std::size_t pos4 = name.find("_&_", pos3 + 7);
                if (pos4 != std::string::npos) {
                    name.replace(pos2, pos4 + 3 - pos2,
                                 name.substr(pos2 + 6, pos3 - (pos2 + 6)));
                    pos = pos + pos3 - pos2 - 6;
                    found = true;
                }
            }
        }
    } while (found);
    return name;
}

std::string normaliseDeliveryCode(const string& code) {
    static const std::map<char, int> deliveryMonthMap = {
        {'F', QuantLib::Month::Jan}, {'G', QuantLib::Month::Feb}, {'H', QuantLib::Month::Mar},
        {'J', QuantLib::Month::Apr}, {'K', QuantLib::Month::May}, {'M', QuantLib::Month::Jun},
        {'N', QuantLib::Month::Jul}, {'Q', QuantLib::Month::Aug}, {'U', QuantLib::Month::Sep},
        {'V', QuantLib::Month::Oct}, {'X', QuantLib::Month::Nov}, {'Z', QuantLib::Month::Dec},
    };
    if (!code.empty()) {
        char deliveryMonthCode = code.front();
        auto it = deliveryMonthMap.find(deliveryMonthCode);
        if (it != deliveryMonthMap.end()) {
            int month = it->second;
            std::string yearStr = code.substr(1);
            if (yearStr.empty() || !std::all_of(yearStr.begin(), yearStr.end(), ::isdigit))
                return code;

            int year = std::stoi(yearStr);
            if (yearStr.size() == 1) {
                Date today = Settings::instance().evaluationDate();
                int currentYear = static_cast<int>(today.year());
                int currentYearDecade = (currentYear / 10) * 10;
                year += currentYearDecade; // current decade
            } else if (yearStr.size() == 2) {
                year += 2000; // current century
            } else if (yearStr.size() == 4) {
                // keep year as is
            } else {
                return code; // invalid format
            }
            std::ostringstream oss;
            oss << year << "-" << std::setw(2) << std::setfill('0') << month;
            return oss.str();
        }
    }
    return code;
}

QuantLib::ext::shared_ptr<QuantExt::FxIndex> buildFxIndex(const string& fxIndex, const string& domestic, const string& foreign,
                                                  const QuantLib::ext::shared_ptr<Market>& market, const string& configuration,
                                                  bool useXbsCurves) {

    auto fxInd = parseFxIndex(fxIndex);

    string source = fxInd->sourceCurrency().code();
    string target = fxInd->targetCurrency().code();
    string family = fxInd->familyName();

    fxInd = *market->fxIndex("FX-" + family + "-" + foreign + "-" + domestic, configuration);

    QL_REQUIRE((domestic == target && foreign == source) || (domestic == source && foreign == target),
               "buildFxIndex(): index '" << fxIndex << "' does not match given currencies " << domestic << ", "
                                         << foreign);

    if (!useXbsCurves)
        return fxInd;

    return fxInd->clone(Handle<Quote>(), xccyYieldCurve(market, foreign, configuration),
                        xccyYieldCurve(market, domestic, configuration));
}

namespace {

tuple<string, string, string> parseFxIndexOrPair(const string& indexOrPair) {
    if (isFxIndex(indexOrPair)) {
        auto fxIndex = parseFxIndex(indexOrPair);
        return { fxIndex->sourceCurrency().code(), fxIndex->targetCurrency().code(), fxIndex->familyName() };
    } else {
        QL_REQUIRE(indexOrPair.size() == 6, "parseFxIndexOrPair: index must be an FXIndex of form FX-ECB-EUR-USD, "
            "or a currency pair e.g. EURUSD but got '" + indexOrPair + "'");
        return { indexOrPair.substr(0, 3), indexOrPair.substr(3), "GENERIC" };
    }
}

// Given a commodity forward convention, return a corresponding FX convention. Used in getFxConvention below.
ext::shared_ptr<FXConvention> convertToFxConvention(const ext::shared_ptr<CommodityForwardConvention>& commFwdConv,
    const string& sourceCcy, const string& targetCcy) {

    // The old code when taking returning `std::tuple<Natural, Calendar, BusinessDayConvention>` for conventions in 
    // `getFxIndexConventions` used `std::make_tuple(0, comCon->advanceCalendar(), comCon->bdc())` when it encountered 
    // a commodity forward convention. Keeping `0` as spot here by having an empty vector of settlement rules in the FX
    // convention. May want to update this later if needed.
    FXConvention::SettlementData sd{commFwdConv->strAdvanceCalendar(), {}};

    string spotRelative = commFwdConv->spotRelative() ? "true" : "false";
    string bdc = to_string(commFwdConv->bdc());
    return ext::make_shared<FXConvention>(commFwdConv->id(), sd, sourceCcy, targetCcy, "1", spotRelative, "", bdc);
}

void addToRules(vector<FXConvention::SettlementRule>& rules, const string& ccy) {
    if (CurrencyParser::instance().isPseudoCurrency(ccy) || ccy == "USD") {
        // USD is the default calendar for pseudo currencies.
        rules.emplace_back(ccy, 2, "USD", false);
    } else {
        // Test that `ccy` can be parsed as calendar and if so, use it as the rule calendar.
        // Otherwise use USD as a default calendar.
        Calendar test;
        if (tryParse<Calendar>(ccy, test, parseCalendar))
            rules.emplace_back(ccy, 2, ccy, true);
        else
            rules.emplace_back(ccy, 2, "USD", false);
    }
}

}

ext::shared_ptr<FXConvention> getFxConvention(const string& indexOrPair) {

    auto [sourceCcy, targetCcy, fixingSource] = parseFxIndexOrPair(indexOrPair);

    // Convention name.
    string convName = "FX-" + fixingSource + "-" + sourceCcy + "-" + targetCcy;

    // Degenerate case.
    if (sourceCcy == targetCcy) {
        FXConvention::SettlementData sd;
        return ext::make_shared<FXConvention>(convName, sd, sourceCcy, targetCcy, "1");
    }

    // Repository of conventions.
    const auto& conventions = InstrumentConventions::instance().conventions();

    // For brevity below.
    using ConvType = Convention::Type;

    // Do we have a convention matching the convention name.
    if (auto res = conventions->get(convName, ConvType::FX); res.first) {
        auto fxConv = ext::dynamic_pointer_cast<FXConvention>(res.second);
        QL_REQUIRE(fxConv, "getFxConvention: expected '" << convName << "' to be an FXConvention");
        return fxConv;
    }

    // Do we have a convention matching the inverse convention name.
    string invConvName = "FX-" + fixingSource + "-" + targetCcy + "-" + sourceCcy;
    if (auto res = conventions->get(invConvName, ConvType::FX); res.first) {
        auto fxConv = ext::dynamic_pointer_cast<FXConvention>(res.second);
        QL_REQUIRE(fxConv, "getFxConvention: expected '" << invConvName << "' to be an FXConvention");
        return fxConv;
    }

    // Do we have a convention matching the currency pair or its inverse.
    if (auto res = conventions->getFxConventionSafe(sourceCcy, targetCcy))
        return res;

    // If either source or target is a pseudo currency, check for CommodityForwardConvention and return an 
    // FXConvention corresponding to the commodity forward convention details.
    if (CurrencyParser::instance().isPseudoCurrency(sourceCcy) || CurrencyParser::instance().isPseudoCurrency(targetCcy)) {
        // Check convention name
        if (auto res = conventions->get(convName, ConvType::CommodityForward); res.first) {
            auto commFwdConv = ext::dynamic_pointer_cast<CommodityForwardConvention>(res.second);
            QL_REQUIRE(commFwdConv, "getFxConvention: expected '" << convName
                << "' to be a CommodityForwardConvention");
            return convertToFxConvention(commFwdConv, sourceCcy, targetCcy);
        }
        // Check inverse convention name.
        if (auto res = conventions->get(invConvName, ConvType::CommodityForward); res.first) {
            auto commFwdConv = ext::dynamic_pointer_cast<CommodityForwardConvention>(res.second);
            QL_REQUIRE(commFwdConv, "getFxConvention: expected '" << invConvName
                << "' to be a CommodityForwardConvention");
            return convertToFxConvention(commFwdConv, sourceCcy, targetCcy);
        }
    }

    // If we haven't found anything yet, build up a default.
    vector<FXConvention::SettlementRule> rules;
    addToRules(rules, sourceCcy);
    addToRules(rules, targetCcy);

    // Try to use the two currencies to create a joint settlement calendar. If it fails, use USD.
    string settleCalendar = "USD";
    string jointCalendar = sourceCcy + "," + targetCcy;
    Calendar test;
    if (tryParse<Calendar>(jointCalendar, test, parseCalendar))
        settleCalendar = jointCalendar;

    // Settlement data
    FXConvention::SettlementData sd{ settleCalendar, rules };

    // Default FX convention.
    return ext::make_shared<FXConvention>(convName, sd, sourceCcy, targetCcy, "1");
}

tuple<Natural, Calendar, BusinessDayConvention> getFxIndexConventions(const string& indexOrPair) {
    auto fxConv = getFxConvention(indexOrPair);
    const auto& settleConv = fxConv->settlementConvention();
    if (settleConv)
        return { settleConv->maxLag(), settleConv->settlementCalendar(), fxConv->convention() };
    else
        return { fxConv->spotDays(), fxConv->advanceCalendar(), fxConv->convention()};
}

std::pair<std::string, QuantLib::Period> splitCurveIdWithTenor(const std::string& creditCurveId) {
    Size pos = creditCurveId.rfind("_");
    if (pos != std::string::npos) {
        Period term;
        string termString = creditCurveId.substr(pos + 1, creditCurveId.length());
        if (tryParse<Period>(termString, term, parsePeriod)) {
            return make_pair(creditCurveId.substr(0, pos), term);
        }
    }
    return make_pair(creditCurveId, 0 * Days);
}

QuantLib::Handle<QuantExt::CreditCurve> indexCdsDefaultCurve(const QuantLib::ext::shared_ptr<Market>& market,
                                                             const std::string& creditCurveId,
                                                             const std::string& config) {
    try {
        return market->defaultCurve(creditCurveId, config);
    } catch (...) {
        DLOG("indexCdsDefaultCurve: could not get '" << creditCurveId << "', fall back on curve id without tenor.");
    }

    auto p = splitCurveIdWithTenor(creditCurveId);
    return market->defaultCurve(p.first, config);
}

Handle<QuantExt::BaseCorrelationTermStructure>
indexTrancheBaseCorrelationCurve(const QuantLib::ext::shared_ptr<Market>& market,
                                 const std::string& baseCorrelationCurveId, const std::string& configuration) {
    Handle<QuantExt::BaseCorrelationTermStructure> curve;
    try {
        return market->baseCorrelation(baseCorrelationCurveId, configuration);
    } catch (const std::exception&) {
        DLOG("Could not find base correlation curve " << baseCorrelationCurveId
                                                      << ", fall back on curve id without tenor.");
    }
    auto p = splitCurveIdWithTenor(baseCorrelationCurveId);
    return market->baseCorrelation(p.first, configuration);
}

std::pair<QuantLib::Month, QuantLib::Natural> getMonthYear(const std::string& expiry) {
    Date d = parseDate(expiry + "-01");
    return std::make_pair(d.month(), d.year());
}

std::pair<Date, Date> getOiFutureStartEndDate(QuantLib::Month contractMonth, QuantLib::Natural contractYear, QuantLib::Period tenor,
                                              FutureConvention::DateGenerationRule rule, const Calendar& calendar) {
    // Create a Overnight index future helper
    Date startDate, endDate;
    if (rule == FutureConvention::DateGenerationRule::IMM) {
        Date refStart = Date(1, contractMonth, contractYear);
        Date refEnd = refStart + tenor;
        startDate = IMM::nextDate(refStart, false);
        endDate = IMM::nextDate(refEnd, false);
    } else if (rule  == FutureConvention::DateGenerationRule::FirstDayOfMonth) {
        startDate = calendar.adjust(Date(1, contractMonth, contractYear), Following);
        endDate = calendar.adjust(Date(1, contractMonth, contractYear) + tenor, Following);
    }
    return std::make_pair(startDate, endDate);
}

Date getMmFutureExpiryDate(QuantLib::Month expiryMonth, QuantLib::Natural expiryYear,
                           FutureConvention::DateGenerationRule rule) {
    Date refDate(1, expiryMonth, expiryYear);

    if (rule == FutureConvention::DateGenerationRule::IMM) {
        return IMM::nextDate(refDate, false);  // Third Wednesday
    } else if (rule == FutureConvention::DateGenerationRule::IMMEUR) {
        // Two TARGET business days before the third Wednesday of the expiry month (e.g. EUR-EURIBOR-3M futures).
        auto thirdWednesday = IMM::nextDate(refDate, false); 
        return Germany(Germany::Eurex).advance(thirdWednesday, -2, Days, Preceding);  
    } else if (rule == FutureConvention::DateGenerationRule::IMMAUD) {
        // Second Thursday of the expiry month (e.g. AUD-BBSW-3M futures).
        return Date::nthWeekday(2, Thursday, expiryMonth, expiryYear);
    } else if (rule == FutureConvention::DateGenerationRule::IMMNZD) {
        // First Wednesday on or after the 9th: the 2nd Wednesday if it falls on day >= 9, otherwise the 3rd.
        Date w2 = Date::nthWeekday(2, Wednesday, expiryMonth, expiryYear);
        return w2 >= Date(9, expiryMonth, expiryYear) ? w2 : Date::nthWeekday(3, Wednesday, expiryMonth, expiryYear);
    } else if (rule == FutureConvention::DateGenerationRule::IMMCAD) {
        // Two GB+CA business days before the third Wednesday of the expiry month.
        return JointCalendar(std::vector<Calendar>{UnitedKingdom(), Canada()})
            .advance(Date::nthWeekday(3, Wednesday, expiryMonth, expiryYear), -2, Days, Preceding);
    } else {
        QL_FAIL("getMmFutureExpiryDate: DateGenerationRule '" << rule << "' not supported for MM Futures");
    }
}

Date getMmFutureNextDate(QuantLib::Month expiryMonth, QuantLib::Natural expiryYear,
                         FutureConvention::DateGenerationRule rule, const QuantLib::Period& gapToNextFuture) {
    Date nextDeliveryMonth = Date(1, expiryMonth, expiryYear) + gapToNextFuture;
    return getMmFutureExpiryDate(nextDeliveryMonth.month(), nextDeliveryMonth.year(), rule);
}

Date getMmFutureEndDate(const QuantLib::ext::shared_ptr<QuantLib::IborIndex>& index, const Date& startDate,
                        Month expiryMonth, Natural expiryYear, FutureConvention::MmFutureDate dateType,
                        FutureConvention::DateGenerationRule rule) {
    if (dateType == FutureConvention::MmFutureDate::IndexMaturity) {
        QL_REQUIRE(index, "getMmFutureEndDate: null index");
        return index->maturityDate(startDate);
    }
    return getMmFutureNextDate(expiryMonth, expiryYear, rule);
}

std::string fxIndexNameForDailyLowsOrHighs(const QuantLib::ext::shared_ptr<QuantExt::FxIndex>& fxIndex, bool lows) {
    if (fxIndex == nullptr) {
        WLOG("fxIndexNameForDailyLowsOrHighs: fxIndex is null, can not derive index name for lows");
        return std::string();
    }
    std::string oreName;
    std::string indexFamilyName = fxIndex->familyName();
    try {
        oreName = IndexNameTranslator::instance().oreName(fxIndex->name());
    } catch (const std::exception& e) {
        WLOG("fxIndexNameForDailyLowsOrHighs: could not get ore name for fx index " << fxIndex->name());
        return std::string();
    }
    // Dont support generic indices
    if (!isFxIndex(oreName)) {
        return std::string();
    }

    DLOG("Got oreName " << oreName);
    std::string lowHigh = lows ? "_LOW" : "_HIGH";
    return oreName.replace(oreName.find(indexFamilyName), indexFamilyName.size(), indexFamilyName + lowHigh);
}

std::string fxIndexNameForDailyLows(const QuantLib::ext::shared_ptr<QuantExt::FxIndex>& fxIndex) {
    return fxIndexNameForDailyLowsOrHighs(fxIndex, true);
}

std::string fxIndexNameForDailyHighs(const QuantLib::ext::shared_ptr<QuantExt::FxIndex>& fxIndex) {
    return fxIndexNameForDailyLowsOrHighs(fxIndex, false);
}

bool parseCommodityCalendarSpreadVolSurfaceName(const std::string& name, std::string& underlyingName, int& offset) {
    static const std::string tag = "_CALENDAR_SPREAD_";

    underlyingName.clear();
    offset = 0;

    const auto pos = name.rfind(tag);
    if (pos == string::npos || pos == 0)
        return false;

    if (name.find(tag) != pos)
        return false;

    const string offsetString = name.substr(pos + tag.size());
    if (offsetString.empty())
        return false;

    int parsedOffset;
    try {
        parsedOffset = parseInteger(offsetString);
    } catch (...) {
        return false;
    }

    if (parsedOffset == 0)
        return false;

    underlyingName = name.substr(0, pos);
    offset = parsedOffset;
    return true;
}

QuantLib::ext::shared_ptr<QuantExt::PriceTermStructure>
getCalendarSpreadPriceCurve(const ore::data::Market* market, const std::string& name, const std::string& configuration,
                            int offset, const QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator>& expCalc) {
    QL_REQUIRE(market != nullptr, "market is required to build calendar spread price curve for " << name);
    Handle<QuantExt::PriceTermStructure> configuredSpreadCurve;
    try {
        configuredSpreadCurve = market->commodityPriceCurve(name, configuration);
    } catch (const std::exception&) {
        configuredSpreadCurve = Handle<QuantExt::PriceTermStructure>();
    }

    if (!configuredSpreadCurve.empty()) {
        DLOG("Using existing commodity price curve for calendar spread vol surface " << name);
        return *configuredSpreadCurve;
    }

    DLOG("Commodity price curve for " << name
                                      << " is not available, will build calendar spread price curve from underlying");

    string commodityName;
    int offsetFromName;
    bool parsed = parseCommodityCalendarSpreadVolSurfaceName(name, commodityName, offsetFromName);
    QL_REQUIRE(parsed, "Calendar spread commodity volatility surface "
                           << name << " should have format [underlying]_CALENDAR_SPREAD_[offset]");
    QL_REQUIRE(offsetFromName == offset, "Calendar spread offset from name "
                                             << offsetFromName << " does not match config offset " << offset << " for "
                                             << name);
    auto underlyingPriceCurve = market->commodityPriceCurve(commodityName, configuration);
    QL_REQUIRE(!underlyingPriceCurve.empty(),
               "Underlying commodity price curve "
                   << commodityName << " is required to build calendar spread volatility surface " << name);
    DLOG("Building calendar spread price curve for " << name << " from underlying " << commodityName);
    return QuantLib::ext::make_shared<QuantExt::CalendarSpreadFuturePriceTermStructure>(underlyingPriceCurve, expCalc, offset);
}

QuantLib::ext::shared_ptr<QuantExt::PriceTermStructure> getCalendarSpreadPriceCurve(const ore::data::Market* market,
                                                                          const std::string& name,
                                                                          const std::string& configuration, int offset,
                                                                          const std::string& conventionId) {
    QL_REQUIRE(market != nullptr, "market is required to build calendar spread price curve for " << name);
    // If the market already has the curve, return it without requiring valid conventions
    try {
        auto h = market->commodityPriceCurve(name, configuration);
        if (!h.empty()) {
            DLOG("Using existing commodity price curve for calendar spread vol surface " << name);
            return *h;
        }
    } catch (const std::exception&) {
    }

    QL_REQUIRE(!conventionId.empty(),
               "Future conventions id is required to build calendar spread volatility surface " << name);
    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();
    QL_REQUIRE(conventions->has(conventionId), "Convention " << conventionId << " not found.");
    auto convention = QuantLib::ext::dynamic_pointer_cast<CommodityFutureConvention>(conventions->get(conventionId));
    QL_REQUIRE(convention != nullptr,
               "Convention with ID '" << conventionId << "' should be of type CommodityFutureConvention");
    auto expCalc = QuantLib::ext::make_shared<ConventionsBasedFutureExpiry>(*convention);
    return getCalendarSpreadPriceCurve(market, name, configuration, offset, expCalc);
}

std::pair<std::string, std::string> getSecurityFamilyAndSuffix(const std::string& s) {
    std::vector<string> tokens;
    split(tokens, s, boost::is_any_of("-"));
    QL_REQUIRE(tokens.size() >= 2, "Generic Bond Index with at least two tokens separated by - expected, found " << s);
    return std::make_pair(
        std::accumulate(tokens.begin(), std::prev(tokens.end()), std::string(),
                        [](const std::string& s, const std::string& t) { return s + (!s.empty() ? "-" : "") + t; }),
        tokens.back());
}

} // namespace data
} // namespace ore

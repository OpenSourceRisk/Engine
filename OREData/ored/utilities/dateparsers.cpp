/*
 Copyright (C) 2016-2021 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
 All rights reserved.

 This file is part of ORE, a free-software/open-source library
 for transparent pricing and risk analysis - http://opensourcerisk.org

 ORE is free software: you can redistribute it and/or modify it
 under the terms of the Modified BSD License. You should have received a
 copy of the license along with this program.
 The license is also available online at <http://opensourcerisk.org>

 This program is distributed on the basis that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the license for more details.
*/

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/calendarparser.hpp>

#include <qle/time/monthcounter.hpp>
#include <qle/time/yearcounter.hpp>

#include <ql/errors.hpp>
#include <ql/settings.hpp>
#include <ql/time/daycounters/all.hpp>
#include <ql/utilities/dataparsers.hpp>

#include <boost/algorithm/string.hpp>

#include <cctype>
#include <iterator>
#include <map>
#include <regex>
#include <string_view>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

Date parseDate(const string& s) {
    // TODO: review

    if (s == "")
        return Date();

    // ISO 8601 datetime: <date>T<HH:MM[:SS[.ffffff]]>[Z|+HH:MM|-HH:MM], returned in UTC
    if (auto t = s.find('T'); t != string::npos) {
#ifdef QL_HIGH_RESOLUTION_DATE
        static const std::regex timeOfDay(
            "^(\\d{2}):(\\d{2})(?::(\\d{2})(?:\\.(\\d{1,6}))?)?(?:Z|([+-])(\\d{2}):(\\d{2}))?$");
        std::smatch m;
        const string time = s.substr(t + 1);
        QL_REQUIRE(std::regex_match(time, m, timeOfDay), "invalid time of day \""
                                                             << time << "\" in \"" << s
                                                             << "\", HH:MM[:SS[.ffffff]][Z|+HH:MM|-HH:MM] required");
        const Date d = parseDate(s.substr(0, t));
        const int hh = std::stoi(m[1]), mm = std::stoi(m[2]), ss = m[3].matched ? std::stoi(m[3]) : 0;
        QL_REQUIRE(hh < 24 && mm < 60 && ss < 60, "time of day out of range in \"" << s << "\"");
        const int us = m[4].matched ? std::stoi(m[4].str() + string(6 - m[4].length(), '0')) : 0;
        const Date local(d.dayOfMonth(), d.month(), d.year(), hh, mm, ss, us / 1000, us % 1000);
        if (!m[5].matched)
            return local;
        const int oh = std::stoi(m[6]), om = std::stoi(m[7]);
        QL_REQUIRE(oh < 24 && om < 60, "UTC offset out of range in \"" << s << "\"");
        const boost::posix_time::minutes offset((m[5] == "+" ? 1 : -1) * (oh * 60 + om));
        return Date(local.dateTime() - offset);
#else
        QL_FAIL("cannot parse datetime \"" << s << "\": time of day requires a build with QL_HIGH_RESOLUTION_DATE");
#endif
    }

    // guess formats from token number and sizes
    // check permissible lengths
    QL_REQUIRE((s.size() >= 3 && s.size() <= 6) || s.size() == 8 || s.size() == 10,
               "invalid date format of \"" << s << "\", date string length 8 or 10 or between 3 and 6 required");

    vector<string> tokens;
    boost::split(tokens, s, boost::is_any_of("-/.:"));

    if (tokens.size() == 1) {
        if (s.size() == 8) {
            // yyyymmdd
            int y = parseInteger(s.substr(0, 4));
            int m = parseInteger(s.substr(4, 2));
            int d = parseInteger(s.substr(6, 2));
            return Date(d, Month(m), y);
        } else if (s.size() >= 3 && s.size() <= 6) {
            // Excel format
            // Boundaries will be checked by Date constructor
            // Boundaries are minDate = 367 i.e. Jan 1st, 1901
            // and maxDate = 109574 i.e. Dec 31st, 2199
            BigInteger serial = parseInteger(s);
            return Date(serial);
        }
    } else if (tokens.size() == 3) {
        if (tokens[0].size() == 4) {
            // yyyy-mm-dd
            // yyyy/mm/dd
            // yyyy.mm.dd
            int y = parseInteger(tokens[0]);
            int m = parseInteger(tokens[1]);
            int d = parseInteger(tokens[2]);
            return Date(d, Month(m), y);
        } else if (tokens[0].size() == 2) {
            // dd-mm-yy
            // dd/mm/yy
            // dd.mm.yy
            // dd-mm-yyyy
            // dd/mm/yyyy
            // dd.mm.yyyy
            int d = parseInteger(tokens[0]);
            int m = parseInteger(tokens[1]);
            int y = parseInteger(tokens[2]);
            if (y < 100) {
                if (y > 80)
                    y += 1900;
                else
                    y += 2000;
            }
            return Date(d, Month(m), y);
        }
    }

    QL_FAIL("Cannot convert \"" << s << "\" to Date.");
}


Calendar parseCalendar(const string& s) { return CalendarParser::instance().parseCalendar(s); }

bool isOnePeriod(const string& s) {
    if (s.empty())
        return false;
    char c = std::toupper(s.back());
    if (!(c == 'D' || c == 'W' || c == 'M' || c == 'Y'))
        return false;
    for (auto c = s.cbegin(); c != std::next(s.end(), -1); std::advance(c, 1))
        if (*c < '0' || *c > '9')
            return false;
    return true;
}

Period parsePeriod(const string& s) { return PeriodParser::parse(s); }

BusinessDayConvention parseBusinessDayConvention(const string& s) {
    static map<string, BusinessDayConvention> m = {{"F", Following},
                                                   {"Following", Following},
                                                   {"FOLLOWING", Following},
                                                   {"MF", ModifiedFollowing},
                                                   {"ModifiedFollowing", ModifiedFollowing},
                                                   {"Modified Following", ModifiedFollowing},
                                                   {"MODIFIEDF", ModifiedFollowing},
                                                   {"MODFOLLOWING", ModifiedFollowing},
                                                   {"P", Preceding},
                                                   {"Preceding", Preceding},
                                                   {"PRECEDING", Preceding},
                                                   {"MP", ModifiedPreceding},
                                                   {"ModifiedPreceding", ModifiedPreceding},
                                                   {"Modified Preceding", ModifiedPreceding},
                                                   {"MODIFIEDP", ModifiedPreceding},
                                                   {"U", Unadjusted},
                                                   {"Unadjusted", Unadjusted},
                                                   {"INDIFF", Unadjusted},
                                                   {"HalfMonthModifiedFollowing", HalfMonthModifiedFollowing},
                                                   {"HMMF", HalfMonthModifiedFollowing},
                                                   {"Half Month Modified Following", HalfMonthModifiedFollowing},
                                                   {"HALFMONTHMF", HalfMonthModifiedFollowing},
                                                   {"HalfMonthMF", HalfMonthModifiedFollowing},
                                                   {"NEAREST", Nearest},
                                                   {"NONE", Unadjusted},
                                                   {"NotApplicable", Unadjusted}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Cannot convert \"" << s << "\" to BusinessDayConvention");
    }
}

DayCounter parseDayCounter(const string& s) {
    static map<string, DayCounter> m = {{"A360", Actual360()},
                                        {"Actual/360", Actual360()},
                                        {"ACT/360", Actual360()},
                                        {"Act/360", Actual360()},
                                        {"A360 (Incl Last)", Actual360(true)},
                                        {"Actual/360 (Incl Last)", Actual360(true)},
                                        {"ACT/360 (Incl Last)", Actual360(true)},
                                        {"Act/360 (Incl Last)", Actual360(true)},
                                        {"A365", Actual365Fixed()},
                                        {"A365F", Actual365Fixed()},
                                        {"Actual/365 (Fixed)", Actual365Fixed()},
                                        {"Actual/365 (fixed)", Actual365Fixed()},
                                        {"ACT/365.FIXED", Actual365Fixed()},
                                        {"ACT/365", Actual365Fixed()},
                                        {"ACT/365L", Actual365Fixed()},
                                        {"Act/365", Actual365Fixed()},
                                        {"Act/365L", Actual365Fixed()},
                                        {"Act/365 (Canadian Bond)", Actual365Fixed(Actual365Fixed::Canadian)},
                                        {"T360", Thirty360(Thirty360::USA)},
                                        {"30/360", Thirty360(Thirty360::USA)},
                                        {"30/360 US", Thirty360(Thirty360::USA)},
                                        {"30/360 (US)", Thirty360(Thirty360::USA)},
                                        {"30/360 NASD", Thirty360(Thirty360::NASD)},
                                        {"30U/360", Thirty360(Thirty360::USA)},
                                        {"30US/360", Thirty360(Thirty360::USA)},
                                        {"30/360 (Bond Basis)", Thirty360(Thirty360::BondBasis)},
                                        {"ACT/nACT", Thirty360(Thirty360::USA)},
                                        {"30E/360 (Eurobond Basis)", Thirty360(Thirty360::European)},
                                        {"30/360 AIBD (Euro)", Thirty360(Thirty360::European)},
                                        {"30E/360.ICMA", Thirty360(Thirty360::European)},
                                        {"30E/360 ICMA", Thirty360(Thirty360::European)},
                                        {"30E/360", Thirty360(Thirty360::European)},
                                        {"30E/360E", Thirty360(Thirty360::German)},
                                        {"30E/360.ISDA", Thirty360(Thirty360::German)},
                                        {"30E/360 ISDA", Thirty360(Thirty360::German)},
                                        {"30/360 German", Thirty360(Thirty360::German)},
                                        {"30/360 (German)", Thirty360(Thirty360::German)},
                                        {"30/360 Italian", Thirty360(Thirty360::Italian)},
                                        {"30/360 (Italian)", Thirty360(Thirty360::Italian)},
                                        {"ActActISDA", ActualActual(ActualActual::ISDA)},
                                        {"ACT/ACT.ISDA", ActualActual(ActualActual::ISDA)},
                                        {"Actual/Actual (ISDA)", ActualActual(ActualActual::ISDA)},
                                        {"ActualActual (ISDA)", ActualActual(ActualActual::ISDA)},
                                        {"ACT/ACT", ActualActual(ActualActual::ISDA)},
                                        {"Act/Act", ActualActual(ActualActual::ISDA)},
                                        {"ACT29", ActualActual(ActualActual::AFB)},
                                        {"ACT", ActualActual(ActualActual::ISDA)},
                                        {"ActActISMA", ActualActual(ActualActual::ISMA)},
                                        {"Actual/Actual (ISMA)", ActualActual(ActualActual::ISMA)},
                                        {"ActualActual (ISMA)", ActualActual(ActualActual::ISMA)},
                                        {"ACT/ACT.ISMA", ActualActual(ActualActual::ISMA)},
                                        {"ACTB/ACTB", ActualActual(ActualActual::ISMA)},
                                        {"ActB/ActB", ActualActual(ActualActual::ISMA)},
                                        {"ActActICMA", ActualActual(ActualActual::ISMA)},
                                        {"Actual/Actual (ICMA)", ActualActual(ActualActual::ISMA)},
                                        {"ActualActual (ICMA)", ActualActual(ActualActual::ISMA)},
                                        {"ACT/ACT.ICMA", ActualActual(ActualActual::ISMA)},
                                        {"ActActAFB", ActualActual(ActualActual::AFB)},
                                        {"ACT/ACT.AFB", ActualActual(ActualActual::AFB)},
                                        {"Actual/Actual (AFB)", ActualActual(ActualActual::AFB)},
                                        {"1/1", OneDayCounter()},
                                        {"BUS/252", Business252()},
                                        {"Business/252", Business252()},
                                        {"Actual/365 (No Leap)", Actual365Fixed(Actual365Fixed::NoLeap)},
                                        {"Act/365 (NL)", Actual365Fixed(Actual365Fixed::NoLeap)},
                                        {"NL/365", Actual365Fixed(Actual365Fixed::NoLeap)},
                                        {"Actual/365 (JGB)", Actual365Fixed(Actual365Fixed::NoLeap)},
                                        {"Simple", SimpleDayCounter()},
                                        {"Year", YearCounter()},
                                        {"A364", QuantLib::Actual364()},
                                        {"Actual/364", Actual364()},
                                        {"Act/364", Actual364()},
                                        {"ACT/364", Actual364()}, 
                                        {"Month", MonthCounter()}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("DayCounter \"" << s << "\" not recognized");
    }
}


DateGeneration::Rule parseDateGenerationRule(const string& s) {
    static map<string, DateGeneration::Rule> m = {{"Backward", DateGeneration::Backward},
                                                  {"Forward", DateGeneration::Forward},
                                                  {"Zero", DateGeneration::Zero},
                                                  {"ThirdWednesday", DateGeneration::ThirdWednesday},
                                                  {"Twentieth", DateGeneration::Twentieth},
                                                  {"TwentiethIMM", DateGeneration::TwentiethIMM},
                                                  {"OldCDS", DateGeneration::OldCDS},
                                                  {"CDS2015", DateGeneration::CDS2015},
                                                  {"CDS", DateGeneration::CDS},
                                                  {"LastWednesday", DateGeneration::LastWednesday},
                                                  {"NthBusinessDay", DateGeneration::NthBusinessDay},
                                                  {"EighthBusinessDay", DateGeneration::EighthBusinessDay}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Date Generation Rule \"" << s << "\" not recognized");
    }
}

Frequency parseFrequency(const string& s) {
    static map<string, Frequency> m = {{"Z", Once},
                                       {"Once", Once},
                                       {"A", Annual},
                                       {"Annual", Annual},
                                       {"S", Semiannual},
                                       {"Semiannual", Semiannual},
                                       {"Q", Quarterly},
                                       {"Quarterly", Quarterly},
                                       {"B", Bimonthly},
                                       {"Bimonthly", Bimonthly},
                                       {"M", Monthly},
                                       {"Monthly", Monthly},
                                       {"L", EveryFourthWeek},
                                       {"Lunarmonth", EveryFourthWeek},
                                       {"W", Weekly},
                                       {"Weekly", Weekly},
                                       {"D", Daily},
                                       {"Daily", Daily}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Frequency \"" << s << "\" not recognized");
    }
}

Compounding parseCompounding(const string& s) {
    static map<string, Compounding> m = {
        {"Simple", Simple},
        {"Compounded", Compounded},
        {"Continuous", Continuous},
        {"SimpleThenCompounded", SimpleThenCompounded},
    };

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("Compounding \"" << s << "\" not recognized");
    }
}


QuantLib::Date calculateMporDate(const QuantLib::Size& mporDays, const QuantLib::Date& asOf, const std::string& mporCalendar) {
    QuantLib::Calendar mporCal = parseCalendar(mporCalendar);
    return calculateMporDate(mporDays, mporCal, asOf);
}

QuantLib::Date calculateMporDate(const QuantLib::Size& mporDays, const QuantLib::Calendar& mporCalendar,
                                 const QuantLib::Date& asOf) {
    Date d = asOf;
    if (d == Date())
        d = Settings::instance().evaluationDate();
    return mporCalendar.advance(d, mporDays, QuantLib::Days);

}


std::variant<Date, Period> parseDateOrPeriod(const string& s) {
    QL_REQUIRE(!s.empty(), "Cannot parse empty string as date or period");
    if (std::string_view("DdWwMmYy").find(s.back()) != std::string_view::npos)
        return ore::data::parsePeriod(s);
    return ore::data::parseDate(s);
}

void parseDateOrPeriod(const string& s, Date& d, Period& p, bool& isDate) {
    auto result = parseDateOrPeriod(s);
    if (const auto* date = std::get_if<Date>(&result)) {
        d = *date;
        isDate = true;
    } else {
        p = std::get<Period>(result);
        isDate = false;
    }
}

Weekday parseWeekday(const string& s) {

    static map<string, Weekday> m = {{"Sun", Weekday::Sunday},    {"Mon", Weekday::Monday},   {"Tue", Weekday::Tuesday},
                                     {"Wed", Weekday::Wednesday}, {"Thu", Weekday::Thursday}, {"Fri", Weekday::Friday},
                                     {"Sat", Weekday::Saturday}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("The string \"" << s << "\" is not recognized as a Weekday");
    }
}

Month parseMonth(const string& s) {

    static map<string, Month> m = {
        {"Jan", Month::January},     {"Feb", Month::February},      {"Mar", Month::March},
        {"Apr", Month::April},       {"May", Month::May},           {"Jun", Month::June},
        {"Jul", Month::July},        {"Aug", Month::August},        {"Sep", Month::September},
        {"Oct", Month::October},     {"Nov", Month::November},      {"Dec", Month::December},
        {"January", Month::January}, {"February", Month::February}, {"March", Month::March},
        {"April", Month::April},     {"May", Month::May},           {"June", Month::June},
        {"July", Month::July},       {"August", Month::August},     {"September", Month::September},
        {"October", Month::October}, {"November", Month::November}, {"December", Month::December}};

    auto it = m.find(s);
    if (it != m.end()) {
        return it->second;
    } else {
        QL_FAIL("The string \"" << s << "\" is not recognized as a Month");
    }
}


DateDeltaUnit parseDateDeltaUnit(const string& s) {
    if (s == "BusinessDays") {
        return DateDeltaUnit::BusinessDays;
    } else if (s == "CalendarDays") {
        return DateDeltaUnit::CalendarDays;
    } else {
        QL_FAIL("Invalid DateDeltaUnit: " << s << ". Valid values are: BusinessDays, CalendarDays.");
    }
}

DateDeltaAnchor parseDateDeltaAnchor(const string& s) {
    if (s == "Adjusted") {
        return DateDeltaAnchor::Adjusted;
    } else if (s == "Unadjusted") {
        return DateDeltaAnchor::Unadjusted;
    } else {
        QL_FAIL("Invalid DateDeltaAnchor: " << s << ". Valid values are: Adjusted, Unadjusted.");
    }
}


} // namespace data
} // namespace ore

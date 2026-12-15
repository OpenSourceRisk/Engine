/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 All rights reserved.
*/

#pragma once

#include <ored/utilities/basicparsers.hpp>

#include <qle/time/dateutilities.hpp>

#include <variant>

#include <ql/compounding.hpp>
#include <ql/time/businessdayconvention.hpp>
#include <ql/time/date.hpp>
#include <ql/time/dategenerationrule.hpp>
#include <ql/time/period.hpp>

namespace QuantLib {
class Calendar;
class DayCounter;
} // namespace QuantLib

namespace ore {
namespace data {

//! Convert std::string to QuantLib::Date
/*!
  Accepts an ISO 8601 datetime <date>T<HH:MM[:SS[.ffffff]]>[Z|+HH:MM|-HH:MM], where <date> is any supported date
  format. The result is in UTC: an offset is subtracted, and a datetime without designator is taken as UTC. A time of
  day requires a build with QL_HIGH_RESOLUTION_DATE.
*/
QuantLib::Date parseDate(const string& s);
QuantLib::Calendar parseCalendar(const string& s);
bool isOnePeriod(const string& s);
QuantLib::Period parsePeriod(const string& s);
QuantLib::BusinessDayConvention parseBusinessDayConvention(const string& s);
QuantLib::DayCounter parseDayCounter(const string& s);
QuantLib::DateGeneration::Rule parseDateGenerationRule(const string& s);
QuantLib::Frequency parseFrequency(const string& s);
QuantLib::Compounding parseCompounding(const string& s);
QuantLib::Weekday parseWeekday(const std::string& s);
QuantLib::Month parseMonth(const std::string& s);

std::variant<QuantLib::Date, QuantLib::Period> parseDateOrPeriod(const string& s);
void parseDateOrPeriod(const string& s, QuantLib::Date& d, QuantLib::Period& p, bool& isDate);

QuantLib::Date calculateMporDate(const QuantLib::Size& mporDays, const QuantLib::Date& asOf = QuantLib::Date(),
                                 const std::string& mporCalendar = "US");
QuantLib::Date calculateMporDate(const QuantLib::Size& mporDays, const QuantLib::Calendar& mporCalendar,
                                 const QuantLib::Date& asOf = QuantLib::Date());

QuantExt::DateDeltaUnit parseDateDeltaUnit(const std::string& s);
QuantExt::DateDeltaAnchor parseDateDeltaAnchor(const std::string& s);

} // namespace data
} // namespace ore

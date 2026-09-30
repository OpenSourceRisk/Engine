/*
 Copyright (C) 2015 Peter Caspers
 This file is part of QuantLib, a free-software/open-source library
 for financial quantitative analysts and developers - http://quantlib.org/
 QuantLib is free software: you can redistribute it and/or modify it
 under the terms of the QuantLib license.  You should have received a
 copy of the license along with this program.
 <quantlib-dev@lists.sf.net>. The license is also available online at
 <http://quantlib.org/license.shtml>.
 This program is distributed in the hope that it will be useful, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 FOR A PARTICULAR PURPOSE.  See the license for more details.
*/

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

#include <boost/algorithm/string.hpp>
#include <ql/currencies/exchangeratemanager.hpp>
#include <ql/math/functional.hpp>
#include <ql/quotes/derivedquote.hpp>
#include <ql/quotes/simplequote.hpp>
#include <qle/indexes/fxindex.hpp>

using namespace std;
using namespace QuantLib;

namespace QuantExt {

FxQuoteBase::FxQuoteBase(
    Handle<Quote> quote,
    Handle<YieldTermStructure> sourceYts,
    Handle<YieldTermStructure> targetYts,
    Natural fixingDays,
    Calendar fixingCalendar,
    ext::optional<FxSettlementConvention> settlementConvention,
    Conversion conversion)
    : quote_(std::move(quote)),
      sourceYts_(std::move(sourceYts)),
      targetYts_(std::move(targetYts)),
      fixingDays_(fixingDays),
      fixingCalendar_(std::move(fixingCalendar)),
      settlementConvention_(std::move(settlementConvention)),
      conversion_(conversion) {
    registerWith(quote_);
    registerWith(sourceYts_);
    registerWith(targetYts_);
}

Real FxQuoteBase::value() const {
    calculate();
    QL_ENSURE(value_ != Null<Real>(), "FxQuoteBase: invalid FX quote");
    return value_;
}

void FxQuoteBase::calculate() const {
    value_ = Null<Real>();

    if (quote_.empty() || !quote_->isValid()) {
        return;
    }

    bool hasNoSettlementLag = settlementConvention_ ? settlementConvention_->maxLag() == 0 : fixingDays_ == 0;
    if (hasNoSettlementLag || sourceYts_.empty() || targetYts_.empty()) {
        value_ = quote_->value();
        return;
    }

    const Date& today = sourceYts_->referenceDate();
    Date valueDate = settlementConvention_ ? spotDate(*settlementConvention_, today)
                                           : fixingCalendar_.advance(today, fixingDays_, Days);

    Real sourceDiscount = sourceYts_->discount(valueDate);
    Real targetDiscount = targetYts_->discount(valueDate);

    switch (conversion_) {
    case Conversion::ToTodaysRate:
        // Used by FxRateQuote to convert a spot quote to a quote for settlement today
        value_ = quote_->value() * targetDiscount / sourceDiscount;
        break;

    case Conversion::ToSpotRate:
        // Used by FxSpotQuote to convert a quote for settlement today to a spot quote
        value_ = quote_->value() * sourceDiscount / targetDiscount;
        break;

    default:
        break;
    }
}

bool FxQuoteBase::isValid() const {
    if (value_ == Null<Real>())
        calculate();
    return value_ != Null<Real>();
}

void FxQuoteBase::update() {
    // Do not recalculate the FX quote immediately. While running direct par sensitivities, the yield-curve 
    // notification cascade is still in progress. A single market-data change can notify many RateHelpers on a 
    // bootstrapped curve, and eagerly calculating here can therefore bootstrap the same curve repeatedly.
    //
    // Finalization preserves the existing behaviour of notifying our observers only when the effective FX quote has 
    // actually changed, but performs the comparison once after the notification cascade has completed.
    //
    // Note: deriving FxQuoteBase from LazyObject was considered here. It would avoid bootstrapping the same curve 
    //       repeatedly in the case above. However it was not suitable because it notifies observers even if the 
    //       effective FX quote has not changed i.e. the logic in `finalizeNotification` below would be lost.
    registerNotificationFinalizer();
}

void FxQuoteBase::finalizeNotification() {
    Real tmp = value_;
    try {
        calculate();
        if (tmp != value_)
            notifyObservers();
    } catch (...) {
        notifyObservers();
    }
}

FxRateQuote::FxRateQuote(
    Handle<Quote> spotQuote,
    Handle<YieldTermStructure> sourceYts,
    Handle<YieldTermStructure> targetYts,
    Natural fixingDays,
    Calendar fixingCalendar,
    ext::optional<FxSettlementConvention> settlementConvention)
    : FxQuoteBase(
        std::move(spotQuote),
        std::move(sourceYts),
        std::move(targetYts),
        fixingDays,
        std::move(fixingCalendar),
        std::move(settlementConvention),
        Conversion::ToTodaysRate) {}

FxSpotQuote::FxSpotQuote(
    Handle<Quote> todaysQuote,
    Handle<YieldTermStructure> sourceYts,
    Handle<YieldTermStructure> targetYts,
    Natural fixingDays,
    Calendar fixingCalendar,
    ext::optional<FxSettlementConvention> settlementConvention)
    : FxQuoteBase(
        std::move(todaysQuote),
        std::move(sourceYts),
        std::move(targetYts),
        fixingDays,
        std::move(fixingCalendar),
        std::move(settlementConvention),
        Conversion::ToSpotRate) {}

FxIndex::FxIndex(const std::string& familyName, Natural fixingDays, const Currency& source, const Currency& target,
                 const Calendar& fixingCalendar, const Handle<YieldTermStructure>& sourceYts,
                 const Handle<YieldTermStructure>& targetYts, bool fixingTriangulation,
                 ext::optional<FxSettlementConvention> settlementConvention)
    : familyName_(familyName), fixingDays_(fixingDays), sourceCurrency_(source), targetCurrency_(target),
      sourceYts_(sourceYts), targetYts_(targetYts), useQuote_(false), fixingCalendar_(fixingCalendar),
      fixingTriangulation_(fixingTriangulation), settlementConvention_(std::move(settlementConvention)) {

    initialise();
}

FxIndex::FxIndex(const std::string& familyName, Natural fixingDays, const Currency& source, const Currency& target,
                 const Calendar& fixingCalendar, Handle<Quote> fxSpot,
                 const Handle<YieldTermStructure>& sourceYts, const Handle<YieldTermStructure>& targetYts,
                 bool fixingTriangulation, ext::optional<FxSettlementConvention> settlementConvention)
    : familyName_(familyName), fixingDays_(fixingDays), sourceCurrency_(source), targetCurrency_(target),
      sourceYts_(sourceYts), targetYts_(targetYts), fxSpot_(std::move(fxSpot)), useQuote_(true),
      fixingCalendar_(fixingCalendar), fixingTriangulation_(fixingTriangulation),
      settlementConvention_(std::move(settlementConvention)) {

    initialise();
}

void FxIndex::initialise() {
    std::ostringstream tmp;
    tmp << familyName_ << " " << sourceCurrency_.code() << "/" << targetCurrency_.code();
    name_ = tmp.str();
    registerWith(notifier());
    registerWith(fxSpot_);
    registerWith(sourceYts_);
    registerWith(targetYts_);
}

std::tuple<Date, Date, Real> FxIndex::refAndSpot() const {

    QL_REQUIRE(!sourceYts_.empty(), "FxIndex::refAndSpot(): null source yield curve for " << name());
    QL_REQUIRE(!targetYts_.empty(), "FxIndex::refAndSpot(): null target yield curve for " << name());

    // We base the forecast always on the exchange rate and not on today's fixing.
    Real rate;
    if (!useQuote_) {
        rate = ExchangeRateManager::instance().lookup(sourceCurrency_, targetCurrency_).rate();
    } else {
        QL_REQUIRE(!fxSpot_.empty(), "FxIndex::forecastFixing(): fx quote required for " << name());
        rate = fxSpot_->value();
    }

    // We (arbitrarily) use the source yield curve's reference date as the anchor date.
    Date refDate = sourceYts_->referenceDate();

    // If we have a `settlementConvention_`, we use the new logic to determine the spot date. If we don't, we use the 
    // old logic. There are a number of things wrong with the old logic that the `settlementConvention_` fixes:
    // 1) given any date, we should be able to calculate a spot date from it. We should not need to 
    //    adjust the reference date first by an arbitrary index fixing calendar.
    // 2) without the settlement convention, we are conflating two separate things: the FX index fixing calendar and 
    //    the calendar(s) needed to determine the spot date.
    // 3) spot date calculation is more nuanced than simply advance spot days (here named fixing days) on a calendar.
    Date spotDate;
    if (settlementConvention_) {
        spotDate = QuantExt::spotDate(*settlementConvention_, refDate);
    } else {
        Calendar fixingCal = fixingCalendar();
        spotDate = fixingCal.advance(fixingCal.adjust(refDate), fixingDays_, Days);
    }

    return { refDate, spotDate, rate };
}

const Handle<Quote>& FxIndex::fxQuote(bool withSettlementLag) const {

    bool hasNoSettlementLag = settlementConvention_ ? settlementConvention_->maxLag() == 0 : fixingDays_ == 0;
    if (withSettlementLag || hasNoSettlementLag)
        return fxSpot_;

    if (fxRate_.empty()) {
        Handle<Quote> baseQuote = fxSpot_;
        if (!useQuote_) {
            Real rate = ExchangeRateManager::instance().lookup(sourceCurrency_, targetCurrency_).rate();
            baseQuote = Handle<Quote>(ext::make_shared<SimpleQuote>(rate));
        }

        fxRate_ = Handle<Quote>(ext::make_shared<FxRateQuote>(baseQuote, sourceYts_, targetYts_,
            fixingDays_, fixingCalendar_, settlementConvention_));
    }
    return fxRate_;
}

Real FxIndex::fixing(const Date& fixingDate, bool forecastTodaysFixing) const {

    // Note: using an arbitrarily adjusted fixing date below looks incorrect to me. We should really throw if 
    //       `fixingDate` is not a valid fixing date similar to what is done in `InterestRateIndex::fixing`. Leaving 
    //       it as is for now as it may cause too many issues if it is changed. Should revisit later.

    // First, check if we need to forecast.
    Date adjustedFixingDate = fixingCalendar().adjust(fixingDate, Preceding);
    Date today = Settings::instance().evaluationDate();
    if (adjustedFixingDate > today || (adjustedFixingDate == today && forecastTodaysFixing))
        return forecastFixing(adjustedFixingDate);

    // Cases where we are required to return a past fixing or it is an error.
    if (adjustedFixingDate < today || Settings::instance().enforcesTodaysHistoricFixings()) {
        Real result = pastFixing(adjustedFixingDate);
        QL_REQUIRE(result != Null<Real>(), "Missing " << name() << " fixing for " << adjustedFixingDate);
        return result;
    }

    // If have fixing, use it. Otherwise, fall back to forecasting it.
    try {
        // might have been fixed
        if (Real result = pastFixing(adjustedFixingDate); result != Null<Real>())
            return result;
    } catch (const Error&) {
        // fall through and forecast
    }
    return forecastFixing(adjustedFixingDate);
}

Real FxIndex::forecastFixing(const Time& fixingTime) const {

    auto [refDate, spotDate, rate] = refAndSpot();

    // TODO: do we need to add this a class variable?
    //       No, we are in this position because `forecastFixing(const Time& fixingTime)` is a bad interface. We should 
    //       only really have `forecastFixing(const Date& fixingDate)`. We should try to deprecate the time based 
    //       method if possible.
    DayCounter dc = Actual365Fixed();

    // Time from ref to spot date
    Real spotTime = dc.yearFraction(refDate, spotDate);
    Real forwardTime = spotTime + fixingTime;

    QL_REQUIRE(forwardTime > 0.0 || close_enough(forwardTime, 0.0), "FxIndex::forecastFixing(" << fixingTime <<
        "): forwardTime (" << forwardTime << ") is negative for " << name());

    // Compute the forecast applying the usual no arbitrage principle
    Real forward = rate * sourceYts_->discount(forwardTime) * targetYts_->discount(spotTime) /
                   (targetYts_->discount(forwardTime) * sourceYts_->discount(spotTime));

    return forward;
}

Real FxIndex::forecastFixing(const Date& fixingDate) const {

    auto [refDate, spotDate, rate] = refAndSpot();

    // The spot date associated with `fixingDate`. Again, as per comment in `FxIndex::refAndSpot()`, if 
    // `settlementConvention_` is provided, we use the new logic, otherwise the old logic.
    Date fixingValueDate;
    if (settlementConvention_) {
        fixingValueDate = QuantExt::spotDate(*settlementConvention_, fixingDate);
    } else {
        fixingValueDate = valueDate(fixingDate);
    }

    QL_REQUIRE(fixingValueDate >= spotDate, "value date for requested fixing as of " << fixingDate << " ("
        << fixingValueDate << ") must be greater than or equal to today's fixing value date ("
        << spotDate << ") for " << name());

    // compute the forecast applying the usual no arbitrage principle
    Real forward = rate * sourceYts_->discount(fixingValueDate) * targetYts_->discount(spotDate) /
                   (sourceYts_->discount(spotDate) * targetYts_->discount(fixingValueDate));

    return forward;
}

ext::shared_ptr<FxIndex> FxIndex::clone(const Handle<Quote> fxQuote, const Handle<YieldTermStructure>& sourceYts,
    const Handle<YieldTermStructure>& targetYts, const string& familyName) {

    Handle<Quote> quote = fxQuote.empty() ? fxSpot_ : fxQuote;
    Handle<YieldTermStructure> source = sourceYts.empty() ? sourceYts_ : sourceYts;
    Handle<YieldTermStructure> target = targetYts.empty() ? targetYts_ : targetYts;
    string famName = familyName.empty() ? familyName_ : familyName;
    return ext::make_shared<FxIndex>(famName, fixingDays_, sourceCurrency_, targetCurrency_, fixingCalendar_, quote,
        source, target, fixingTriangulation_, settlementConvention_);
}

string FxIndex::name() const { return name_; }

Calendar FxIndex::fixingCalendar() const { return fixingCalendar_; }

bool FxIndex::isValidFixingDate(const Date& d) const { return fixingCalendar().isBusinessDay(d); }

void FxIndex::update() {
    fxRate_ = Handle<Quote>();
    notifyObservers();
}

Date FxIndex::fixingDate(const Date& valueDate) const {
    // Not really a sensible method for an FX index. Effectively asking, given a spot date, what date generated this 
    // spot date. You can have multiple dates that generate the same spot date. For example, EUR/USD on 17 Jun 2026 
    // and 18 Jun 2026 both have 22 Jun 2026 as the spot date.
    // Using the old logic, when `settlementConvention_` is not provided, this is not an issue as it does not 
    // calculate the spot date accurately. We just use an IR fixing style approach to get a unique date.
    // Using the new logic, when `settlementConvention_` is provided, we return the first date prior to `valueDate` 
    // that is a valid FX index fixing date such that it generates a spot date equal to `valueDate`.

    // Just use the old logic for now.
    return fixingCalendar().advance(valueDate, -static_cast<Integer>(fixingDays_), Days);

    // New logic below breaks e.g. EUR/USD, valueDate = 19 Feb 2031.
    // if (!settlementConvention_) {
    //     return fixingCalendar().advance(valueDate, -static_cast<Integer>(fixingDays_), Days);
    // } else {
    //     Date refDate = valueDate;
    //     Date spotDate = QuantExt::spotDate(*settlementConvention_, refDate);
    //     while (spotDate != valueDate) {
    //         QL_REQUIRE(spotDate > valueDate, "FxIndex::fixingDate: expected spot date (" << io::iso_date(spotDate)
    //             << ") greater than value date (" << io::iso_date(valueDate) << ") when determining fixing date.");
    //         refDate = fixingCalendar().advance(refDate, -1, Days);
    //         spotDate = QuantExt::spotDate(*settlementConvention_, refDate);
    //     }
    //     return refDate;
    // }
}

Date FxIndex::valueDate(const Date& fixingDate) const {
    QL_REQUIRE(isValidFixingDate(fixingDate), "FxIndex::valueDate(): " << fixingDate << " is not a valid fixing "
        "date for " << name() << " with fixing calendar " << fixingCalendar().name());

    // Using the old logic, when `settlementConvention_` is not provided, the fixing calendar and fixing days is used 
    // to generate a spot date. Similar to previous comments above, this is not ideal. What we want is for the index's 
    // fixing calendar to determine the dates on the which a spot FX rate is published for this FX index. This can be 
    // any calendar, and in particular unrelated to the calendar(s) used to generate the spot date from a reference 
    // date for the given currency pair. Providing a `settlementConvention_` allows this separation i.e. FX fixing 
    // calendar gives the allowable publication dates and `settlementConvention_` has the calendar(s) and rules to 
    // determine spot date from reference date.
    if (!settlementConvention_) {
        return fixingCalendar().advance(fixingDate, fixingDays_, Days);
    } else {
        return QuantExt::spotDate(*settlementConvention_, fixingDate);
    }
}

ext::optional<Real> FxIndex::historicalFixing(const string& indexName, const Date& fixingDate) const {

    QL_DEPRECATED_DISABLE_WARNING

    const auto& manager = IndexManager::instance();
    if (manager.hasHistoricalFixing(indexName, fixingDate))
        return manager.getHistory(indexName)[fixingDate];

    QL_DEPRECATED_ENABLE_WARNING

    return ext::nullopt;
}

ext::optional<Real> FxIndex::reverseFixing(const Date& fixingDate) const {

    string reverseName = familyName_ + " " + targetCurrency_.code() + "/" + sourceCurrency_.code();
    if (auto fixing = historicalFixing(reverseName, fixingDate))
        return 1.0 / *fixing;

    return ext::nullopt;
}

namespace {

string makeName(const string& familyName, const string& source, const string& target) {
    return familyName + " " + source + "/" + target;
}

pair<string, string> currenciesFromIndexName(const string& indexName) {
    QL_REQUIRE(indexName.size() >= 7, "Invalid FX index name: " << indexName);
    Size length = indexName.size();
    return { indexName.substr(length - 7, 3), indexName.substr(length - 3, 3) };
}

}

ext::optional<Real> FxIndex::triangulatedFixing(const Date& fixingDate) const {

    // We search for a pair of quotes that we can combine to construct the quote required.
    // We only search for a pair of quotes a single step apart.
    //
    // Suppose we want a USDJPY quote and we have EUR based data, there are 4 combinations to consider:
    // 1) EURUSD, EURJPY  => we want EURJPY / EURUSD [Triangulation]
    // 2) EURUSD, JPYEUR  => we want 1 / (EURUSD * JPYEUR) [InverseProduct]
    // 3) USDEUR, EURJPY  => we want USDEUR * EURJPY [Product]
    // 4) USDEUR, JPYEUR  => we want USDEUR / JPYEUR [Triangulation but in the reverse order]

    // USD in example above.
    const string& foreign = sourceCurrency_.code();
    // JPY in example above.
    const string& domestic = targetCurrency_.code();

    QL_DEPRECATED_DISABLE_WARNING
    const auto& manager = IndexManager::instance();
    vector<string> availableIndexes = manager.histories();
    QL_DEPRECATED_ENABLE_WARNING

    for (const string& indexName : availableIndexes) {

        if (!boost::starts_with(indexName, familyName_))
            continue;

        auto optFixing = historicalFixing(indexName, fixingDate);
        if (!optFixing)
            continue;

        // From example above, fx_1 is a quote for EUR/USD (keyDomestic = USD, keyForeign = EUR) or 
        // USD/EUR (keyDomestic = EUR, keyForeign = USD).
        Real fx_1 = *optFixing;
        auto [keyForeign, keyDomestic] = currenciesFromIndexName(indexName);

        // In the example, this branch is where fx_1 is EUR/USD (cases 1 and 2).
        if (foreign == keyDomestic) {
            // Case 1 above, triangulation.
            if (auto fx_2 = historicalFixing(makeName(familyName_, keyForeign, domestic), fixingDate))
                return *fx_2 / fx_1;
            // Case 2 above, inverse product.
            if (auto fx_2 = historicalFixing(makeName(familyName_, domestic, keyForeign), fixingDate))
                return 1.0 / (fx_1 * *fx_2);
        }

        // In the example, this branch is where fx_1 is USD/EUR (cases 3 and 4).
        if (foreign == keyForeign) {
            // Case 3 above, product.
            if (auto fx_2 = historicalFixing(makeName(familyName_, keyDomestic, domestic), fixingDate))
                return fx_1 * *fx_2;
            // Case 4 above, triangulation in reverse order.
            if (auto fx_2 = historicalFixing(makeName(familyName_, domestic, keyDomestic), fixingDate))
                return fx_1 / *fx_2;
        }
    }

    return ext::nullopt;
}

Real FxIndex::pastFixing(const Date& fixingDate) const {

    QL_REQUIRE(isValidFixingDate(fixingDate), fixingDate << "FxIndex::pastFixing(): is not a valid fixing date for "
        << name() << " (calendar is " << fixingCalendar().name() << ")");

    if (Real fixing = timeSeries()[fixingDate]; fixing != Null<Real>())
        return fixing;

    if (!fixingTriangulation_)
        return Null<Real>();

    if (auto reverse = reverseFixing(fixingDate))
        return *reverse;

    if (auto triangulated = triangulatedFixing(fixingDate))
        return *triangulated;

    return Null<Real>();
}

} // namespace QuantExt

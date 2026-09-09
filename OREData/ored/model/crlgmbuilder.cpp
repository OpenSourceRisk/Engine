/*
 Copyright (C) 2020 Quaternion Risk Management Ltd.
 Copyright (C) 2026 AcadiaSoft Inc.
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
#include <qle/models/cdsoptionhelper.hpp>
#include <qle/models/crlgm1fparametrization.hpp>
#include <qle/termstructures/creditcurve.hpp>

#include <ored/model/crlgmbuilder.hpp>
#include <ored/utilities/dategrid.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>
#include <ored/utilities/strike.hpp>

#include <ql/currencies/america.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/time/calendars/weekendsonly.hpp>
#include <ql/time/daycounters/actual360.hpp>
#include <ql/time/schedule.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

CrLgmBuilder::CrLgmBuilder(const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                           const QuantLib::ext::shared_ptr<CrLgmData>& data, const std::string& configuration,
                           const std::string& referenceCalibrationGrid, const std::string& id)
    : market_(market), configuration_(configuration), data_(data),
      referenceCalibrationGrid_(referenceCalibrationGrid), id_(id), name_(data->qualifier()) {

    LOG("CrLgmBuilder for name " << name_ << ", configuration is " << configuration);

    error_ = 0.0;
    marketObserver_ = QuantLib::ext::make_shared<MarketObserver>();

    defaultCurve_ = market_->defaultCurve(name_, configuration_)->curve();
    modelDefaultCurve_.linkTo(*defaultCurve_);
    marketObserver_->addObservable(defaultCurve_);

    if (data_->calibrateA() || data_->calibrateH()) {
        auto currency = data_->ccy().empty() ? USDCurrency() : CurrencyParser::instance().parseCurrency(data_->ccy());
        recovery_ = market_->recoveryRate(name_, configuration_);
        discountCurve_ = market_->discountCurve(currency.code(), configuration_);
        cdsVol_ = market_->cdsVol(name_, configuration_);
        registerWith(cdsVol_);
        marketObserver_->addObservable(recovery_);
        marketObserver_->addObservable(discountCurve_);
    }

    registerWith(marketObserver_);

    // notify observers of all market data changes, not only when not calculated
    alwaysForwardNotifications();
}

QuantLib::ext::shared_ptr<QuantExt::CrLgm1fParametrization> CrLgmBuilder::parametrization() const {
    calculate();
    return parametrization_;
}

std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> CrLgmBuilder::optionBasket() const {
    calculate();
    return optionBasket_;
}

Real CrLgmBuilder::error() const {
    calculate();
    return error_;
}

bool CrLgmBuilder::requiresRecalibration() const {
    return (data_->calibrateA() || data_->calibrateH()) &&
           (referenceDate_ != defaultCurve_->referenceDate() || volSurfaceChanged(false) ||
            marketObserver_->hasUpdated(false) || forceCalibration_);
}

void CrLgmBuilder::performCalculations() const {
    if (requiresRecalibration()) {
        referenceDate_ = defaultCurve_->referenceDate();
        buildOptionBasket();
    }
    referenceDate_ = defaultCurve_->referenceDate();
    initParametrization();
}

void CrLgmBuilder::setCalibrationDone() const {
    marketObserver_->hasUpdated(true);
    volSurfaceChanged(true);
}

void CrLgmBuilder::forceRecalculate() {
    forceCalibration_ = true;
    ModelBuilder::forceRecalculate();
    forceCalibration_ = false;
}

void CrLgmBuilder::initParametrization() const {

    if (parametrizationInitializedOnAnchorDate_ == referenceDate_)
        return;
    parametrizationInitializedOnAnchorDate_ = referenceDate_;

    auto currency = data_->ccy().empty() ? USDCurrency() : CurrencyParser::instance().parseCurrency(data_->ccy());

    Array aTimes, alpha;
    if (data_->aParamType() == ParamType::Constant) {
        QL_REQUIRE(!data_->aValues().empty(), "CrLgmBuilder: initial vol grid must not be empty");
        aTimes = Array(0);
        alpha = Array(1, data_->aValues()[0]);
    } else if (data_->aParamType() == ParamType::Piecewise) {
        if (data_->calibrateA() && data_->calibrationType() == CalibrationType::Bootstrap) {
            QL_REQUIRE(optionExpiries_.size() > 0, "CrLgmBuilder: optionExpiries is empty");
            aTimes = Array(optionExpiries_.begin(), optionExpiries_.end() - 1);
            alpha = Array(aTimes.size() + 1, data_->aValues()[0]);
        } else {
            alpha = Array(data_->aValues().begin(), data_->aValues().end());
            aTimes = Array(data_->aTimes().begin(), data_->aTimes().end());
            QL_REQUIRE(alpha.size() == aTimes.size() + 1, "CrLgmBuilder: vol grids do not match");
        }
    } else
        QL_FAIL("CrLgmBuilder: volatility parametrization type not supported");

    Array hTimes, h;
    if (data_->hParamType() == ParamType::Constant) {
        QL_REQUIRE(!data_->hValues().empty(), "CrLgmBuilder: initial reversion grid must not be empty");
        hTimes = Array(0);
        h = Array(1, data_->hValues()[0]);
    } else if (data_->hParamType() == ParamType::Piecewise) {
        h = Array(data_->hValues().begin(), data_->hValues().end());
        hTimes = Array(data_->hTimes().begin(), data_->hTimes().end());
        QL_REQUIRE(h.size() == hTimes.size() + 1, "CrLgmBuilder: reversion grids do not match");
    } else
        QL_FAIL("CrLgmBuilder: reversion parametrization type not supported");

    if (data_->aParamType() == ParamType::Piecewise || data_->hParamType() == ParamType::Piecewise)
        parametrization_ = QuantLib::ext::make_shared<QuantExt::CrLgm1fPiecewiseConstantParametrization>(
            currency, modelDefaultCurve_, aTimes, alpha, hTimes, h, name_);
    else
        parametrization_ = QuantLib::ext::make_shared<QuantExt::CrLgm1fConstantParametrization>(
            currency, modelDefaultCurve_, alpha[0], h[0], name_);

    QL_REQUIRE(data_->shiftHorizon() >= 0.0, "shift horizon must be non negative");
    QL_REQUIRE(data_->scaling() > 0.0, "scaling must be positive");
    if (data_->shiftHorizon() > 0.0) {
        LOG("Apply shift horizon " << data_->shiftHorizon() << " to the " << name_ << " CR-LGM model");
        parametrization_->shift() = data_->shiftHorizon();
    }
    if (data_->scaling() != 1.0) {
        LOG("Apply scaling " << data_->scaling() << " to the " << name_ << " CR-LGM model");
        parametrization_->scaling() = data_->scaling();
    }
}

Date CrLgmBuilder::optionExpiry(const Size j) const {
    Date today = Settings::instance().evaluationDate();
    bool expiryDateBased;
    Period expiryPb;
    Date expiryDb;
    parseDateOrPeriod(data_->optionExpiries()[j], expiryDb, expiryPb, expiryDateBased);
    if (expiryDateBased)
        return expiryDb;
    Calendar cal = !cdsVol_.empty() && !cdsVol_->calendar().empty() ? cdsVol_->calendar() : WeekendsOnly();
    return cal.advance(today, expiryPb);
}

Period CrLgmBuilder::optionTerm(const Size j) const { return parsePeriod(data_->optionTerms()[j]); }

bool CrLgmBuilder::volSurfaceChanged(const bool updateCache) const {
    bool hasUpdated = false;

    if (cdsVol_.empty())
        return false;

    if (volCache_.size() != optionBasket_.size())
        volCache_ = vector<Real>(optionBasket_.size(), Null<Real>());

    Size optionCounter = 0;
    for (Size j = 0; j < data_->optionExpiries().size(); ++j) {
        if (optionActive_.empty() || !optionActive_[j])
            continue;
        Date expiryDate = optionExpiry(j);
        Period term = optionTerm(j);
        Real atmStrike = cdsVol_->atmStrike(expiryDate, term);
        Real vol = cdsVol_->volatility(expiryDate, term, atmStrike, QuantExt::CreditVolCurve::Type::Spread);
        if (!close_enough(volCache_[optionCounter], vol)) {
            if (updateCache)
                volCache_[optionCounter] = vol;
            hasUpdated = true;
        }
        optionCounter++;
    }
    return hasUpdated;
}

void CrLgmBuilder::buildOptionBasket() const {
    QL_REQUIRE(!data_->optionExpiries().empty(),
               "CrLgmBuilder: no cds option expiries given for calibration of " << name_);
    QL_REQUIRE(data_->optionExpiries().size() == data_->optionTerms().size(),
               "CrLgmBuilder: cds option expiries / terms size mismatch for " << name_);
    QL_REQUIRE(!cdsVol_.empty(), "CrLgmBuilder: cds option vol surface not available for " << name_);

    DLOG("build reference date grid '" << referenceCalibrationGrid_ << "'");
    Date lastRefCalDate = Date::minDate();
    std::vector<Date> referenceCalibrationDates;
    if (!referenceCalibrationGrid_.empty())
        referenceCalibrationDates = DateGrid(referenceCalibrationGrid_).dates();

    // single name cds conventions; the option exercises into a cds of the given term starting at the option expiry
    Calendar cal = cdsVol_->calendar().empty() ? WeekendsOnly() : cdsVol_->calendar();
    Real recovery = recovery_->value();

    optionActive_ = std::vector<bool>(data_->optionExpiries().size(), false);
    optionBasket_.clear();
    std::vector<Time> expiryTimes;
    for (Size j = 0; j < data_->optionExpiries().size(); ++j) {
        Date expiryDate = optionExpiry(j);
        Period term = optionTerm(j);

        // check if we want to keep the helper when a reference calibration grid is given
        auto refCalDate =
            std::lower_bound(referenceCalibrationDates.begin(), referenceCalibrationDates.end(), expiryDate);
        if (refCalDate != referenceCalibrationDates.end() && *refCalDate <= lastRefCalDate)
            continue;

        // only ATM supported currently, helper computes the fair spread as strike
        ore::data::Strike strike = ore::data::parseStrike(data_->optionStrikes()[j]);
        QL_REQUIRE(strike.type == ore::data::Strike::Type::ATM || strike.type == ore::data::Strike::Type::ATMF,
                   "CrLgmBuilder: only ATM cds option strikes supported, got '" << data_->optionStrikes()[j] << "'");

        Real atmStrike = cdsVol_->atmStrike(expiryDate, term);
        Real vol = cdsVol_->volatility(expiryDate, term, atmStrike, QuantExt::CreditVolCurve::Type::Spread);

        // the option exercises into a cds of the given term starting at the option expiry (2y into 5y matures in 7y)
        Date maturity = expiryDate + term;
        Schedule schedule(expiryDate, maturity, 3 * Months, cal, Following, Following, DateGeneration::CDS, false);
        // ensure the cds starts on or after the option expiry (cds date rules may roll the first date back)
        if (schedule.date(0) < expiryDate)
            schedule = Schedule(schedule.date(1), maturity, 3 * Months, cal, Following, Following, DateGeneration::CDS,
                                false);

        auto helper = QuantLib::ext::make_shared<QuantExt::CdsOptionHelper>(
            expiryDate, Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(vol)), Protection::Buyer, schedule,
            Following, Actual360(), defaultCurve_, recovery, discountCurve_, discountCurve_);

        optionActive_[j] = true;
        optionBasket_.push_back(helper);
        helper->performCalculations();
        expiryTimes.push_back(defaultCurve_->timeFromReference(expiryDate));
        DLOG("Added CdsOptionHelper " << name_ << " " << QuantLib::io::iso_date(expiryDate) << " " << term
                                      << " vol=" << vol);
        if (refCalDate != referenceCalibrationDates.end())
            lastRefCalDate = *refCalDate;
    }

    std::sort(expiryTimes.begin(), expiryTimes.end());
    auto itExpiryTime = std::unique(expiryTimes.begin(), expiryTimes.end());
    expiryTimes.resize(std::distance(expiryTimes.begin(), itExpiryTime));

    optionExpiries_ = Array(expiryTimes.size());
    for (Size j = 0; j < expiryTimes.size(); ++j)
        optionExpiries_[j] = expiryTimes[j];
}

} // namespace data
} // namespace ore

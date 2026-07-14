/*
 Copyright (C) 2026 Quaternion Risk Management Ltd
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

#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/quotes/simplequote.hpp>

#include <qle/models/commodityschwartzpiecewiseconstantparametrization.hpp>
#include <qle/models/commodityschwartzconstantparametrization.hpp>
#include <qle/models/futureoptionhelper.hpp>
#include <qle/pricingengines/commodityschwartzfutureoptionengine.hpp>

#include <ored/model/commodityschwartzmodelbuilder.hpp>
#include <ored/model/utilities.hpp>
#include <ored/utilities/dategrid.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>
#include <ored/utilities/strike.hpp>
#include <ored/utilities/commodity.hpp>
#include <ored/utilities/conventionsbasedfutureexpiry.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

CommoditySchwartzModelBuilder::CommoditySchwartzModelBuilder(
                         const QuantLib::ext::shared_ptr<ore::data::Market>& market, const QuantLib::ext::shared_ptr<CommoditySchwartz1fData>& data,
                         const QuantLib::Currency& baseCcy, const std::string& configuration,
                         const std::string& referenceCalibrationGrid)
    : market_(market), configuration_(configuration), data_(data), referenceCalibrationGrid_(referenceCalibrationGrid),
      baseCcy_(baseCcy) {

    optionActive_ = std::vector<bool>(data_->optionExpiries().size(), false);
    marketObserver_ = QuantLib::ext::make_shared<MarketObserver>();
    QuantLib::Currency ccy = ore::data::parseCurrency(data_->currency());

    LOG("Start building CommoditySchwartz model for " << data_->name());

    // get market data
    std::string fxCcyPair = ccy.code() + baseCcy_.code();
    fxSpot_ = market_->fxRate(fxCcyPair, configuration_);
    curve_ = market_->commodityPriceCurve(data_->name(), configuration_);
    vol_ = market_->commodityVolatility(data_->name(), configuration_);

    // register with market observables except vols
    marketObserver_->registerWith(fxSpot_);
    marketObserver_->registerWith(curve_);

    // register the builder with the vol and the market observer
    registerWith(vol_);
    registerWith(marketObserver_);

    // notify observers of all market data changes, not only when not calculated
    alwaysForwardNotifications();
}

void CommoditySchwartzModelBuilder::initParametrization() const {

    QuantLib::Currency ccy = ore::data::parseCurrency(data_->currency());

    if (parametrizationInitializedOnAnchorDate_ == referenceDate_)
        return;
    parametrizationInitializedOnAnchorDate_ = referenceDate_;

    // build option basket and derive parametrization from it
    if (data_->calibrateSigma() || data_->calibrateKappa() || data_->calibrateSeasonality())
        buildOptionBasket();

    Array seasonalityTimes_a, seasonalityValues_a;

    if (data_->seasonalityParamType()  == ParamType::Constant ){
        QL_REQUIRE(data_->seasonalityTimes().size() == 0, "seasonality time grid size 0 expected");
        QL_REQUIRE(data_->seasonalityValues().size() == 1, "initial seasonality grid size 1 expected");
        seasonalityValues_a = Array(data_->seasonalityValues().begin(), data_->seasonalityValues().end());
    } else {
        if (data_->calibrateSeasonality()) { // override
            QL_REQUIRE(optionExpiries_.size() > 0, "optionExpiries is empty");
            // the last expiry is taken, as a(T) is calibrated not \int_{0}^T \sigma_{T-1}(u)du
            seasonalityTimes_a = Array(optionExpiries_.begin(), optionExpiries_.end()); 
            seasonalityValues_a = Array(data_->seasonalityValues().begin(), data_->seasonalityValues().end());
        } else {
            // use input time grid and input alpha array otherwise
            seasonalityTimes_a = Array(data_->seasonalityTimes().begin(), data_->seasonalityTimes().end());
            seasonalityValues_a = Array(data_->seasonalityValues().begin(), data_->seasonalityValues().end());
            QL_REQUIRE(seasonalityValues_a.size() == seasonalityTimes_a.size(), "seasonality grids do not match");
        }
    }
    if (data_->seasonalityParamType() == ParamType::Piecewise)
        parametrization_ = QuantLib::ext::make_shared<QuantExt::CommoditySchwartzPiecewiseConstantParametrization>(ccy, data_->name(), curve_, fxSpot_,
                                                                                                    data_->sigmaValue(), data_->kappaValue(),
                                                                                                    seasonalityTimes_a, seasonalityValues_a, 
                                                                                                    QuantLib::ext::make_shared<QuantLib::NoConstraint>(),
                                                                                                    data_->driftFreeState());
    else if (data_->seasonalityParamType() == ParamType::Constant)
        parametrization_ = QuantLib::ext::make_shared<QuantExt::CommoditySchwartzConstantParametrization>(ccy, data_->name(), curve_, fxSpot_,
                                                                                                    data_->sigmaValue(), data_->kappaValue(),
                                                                                                    seasonalityValues_a[0],
                                                                                                    data_->driftFreeState());
    else
        QL_FAIL("interpolation type not supported for commodity");



    //TODO: constant parametrisation see eqbsmodelbuilder.cpp
    model_ = QuantLib::ext::make_shared<QuantExt::CommoditySchwartzModel>(parametrization_);
    params_[referenceDate_] = model_->params();

}

QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzModel> CommoditySchwartzModelBuilder::model() const {
    calculate();
    return model_;
}

Real CommoditySchwartzModelBuilder::error() const {
    calculate();
    return error_;
}

QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzParametrization> CommoditySchwartzModelBuilder::parametrization() const {
    calculate();
    return parametrization_;
}
std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> CommoditySchwartzModelBuilder::optionBasket() const {
    calculate();
    return optionBasket_;
}

bool CommoditySchwartzModelBuilder::requiresRecalibration() const {
    return (data_->calibrateSigma() || data_->calibrateKappa() || data_->calibrateSeasonality()) &&
           (referenceDate_ != curve_->referenceDate() || volSurfaceChanged(false) ||
            marketObserver_->hasUpdated(false) || forceCalibration_);
}

void CommoditySchwartzModelBuilder::performCalculations() const {
    if (requiresRecalibration()) {
        referenceDate_ = curve_->referenceDate();
        buildOptionBasket();
    }
    referenceDate_ = curve_->referenceDate();
   initParametrization();
}

void CommoditySchwartzModelBuilder::setCalibrationDone() const {
    // reset market observer updated flag
    marketObserver_->hasUpdated(true);
    // update vol cache
    volSurfaceChanged(true);
}

Real CommoditySchwartzModelBuilder::optionStrike(const Size j) const {
    ore::data::Strike strike = ore::data::parseStrike(data_->optionStrikes()[j]);
    Real strikeValue;
    // TODO: Extend strike type coverage
    if (strike.type == ore::data::Strike::Type::ATMF)
        strikeValue = curve_->price(futureExpiry(j), true); // ATMF strike is the forward price of the underlying future
    else if (strike.type == ore::data::Strike::Type::Absolute)
        strikeValue = strike.value;
    else
        QL_FAIL("strike type ATMF or Absolute expected");
    return strikeValue;
}

Date CommoditySchwartzModelBuilder::optionExpiry(const Size j) const {
    Date today = Settings::instance().evaluationDate();
    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();
    QuantLib::ext::shared_ptr<CommodityFutureConvention> commFutureConv;
    QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator> expCalc;
    auto [found, conv] = conventions->get(data_->name(), Convention::Type::CommodityFuture);
    if (found) {
        commFutureConv = QuantLib::ext::dynamic_pointer_cast<CommodityFutureConvention>(conv);
        expCalc = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*commFutureConv);
    }
    return commodityFutureExpiryFromExpiryString(
            today, data_->optionExpiries()[j],
            commFutureConv != nullptr ? commFutureConv->calendar() : QuantLib::NullCalendar(), expCalc, commFutureConv, 0);
}

Date CommoditySchwartzModelBuilder::futureExpiry(const Size j) const {
    auto optionExpiryDate = optionExpiry(j);
    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();
    QuantLib::ext::shared_ptr<CommodityFutureConvention> commFutureConv;
    QuantLib::ext::shared_ptr<QuantExt::FutureExpiryCalculator> expCalc;
    auto [found, conv] = conventions->get(data_->name(), Convention::Type::CommodityFuture);
    if (!found) {
        return optionExpiryDate;    
    }
    commFutureConv = QuantLib::ext::dynamic_pointer_cast<CommodityFutureConvention>(conv);
    expCalc = QuantLib::ext::make_shared<ore::data::ConventionsBasedFutureExpiry>(*commFutureConv);
    return expCalc->nextExpiry(true, optionExpiryDate, 0, false);
}

bool CommoditySchwartzModelBuilder::volSurfaceChanged(const bool updateCache) const {
    bool hasUpdated = false;

    // if cache doesn't exist resize vector
    if (volCache_.size() != optionBasket_.size())
        volCache_ = vector<Real>(optionBasket_.size(), Null<Real>());

    Size optionCounter = 0;
    for (Size j = 0; j < data_->optionExpiries().size(); j++) {
        if (!optionActive_[j])
            continue;
        Real vol = vol_->blackVol(optionExpiry(j), optionStrike(j));
        if (!close_enough(volCache_[optionCounter], vol)) {
            if (updateCache)
                volCache_[optionCounter] = vol;
            hasUpdated = true;
        }
        optionCounter++;
    }
    return hasUpdated;
}

void CommoditySchwartzModelBuilder::buildOptionBasket() const {
    QL_REQUIRE(data_->optionExpiries().size() == data_->optionStrikes().size(), "Commodity option vector size mismatch");

    optionActive_ = std::vector<bool>(data_->optionExpiries().size(), false);

    DLOG("build reference date grid '" << referenceCalibrationGrid_ << "'");
    Date lastRefCalDate = Date::minDate();
    std::vector<Date> referenceCalibrationDates;
    if (!referenceCalibrationGrid_.empty())
        referenceCalibrationDates = DateGrid(referenceCalibrationGrid_).dates();

    std::vector<Time> expiryTimes;
    optionBasket_.clear();
    for (Size j = 0; j < data_->optionExpiries().size(); j++) {

        // may wish to calibrate against specific futures expiry dates...
        Date expiryDate = optionExpiry(j);
        

        // check if we want to keep the helper when a reference calibration grid is given
        auto refCalDate =
            std::lower_bound(referenceCalibrationDates.begin(), referenceCalibrationDates.end(), expiryDate);
        if (refCalDate == referenceCalibrationDates.end() || *refCalDate > lastRefCalDate) {
            optionActive_[j] = true;
            Real strikeValue = optionStrike(j);
            Date futureExpiryDate = futureExpiry(j);
            Handle<Quote> volQuote(QuantLib::ext::make_shared<SimpleQuote>(vol_->blackVol(expiryDate, strikeValue)));
            QuantLib::ext::shared_ptr<QuantExt::FutureOptionHelper> helper = QuantLib::ext::make_shared<QuantExt::FutureOptionHelper>(
                expiryDate, futureExpiryDate, strikeValue, curve_, volQuote, data_->calibrationErrorType());
            optionBasket_.push_back(helper);
            helper->performCalculations();
            // Seasonality parameters are at time T (future expiry) and not T' (option expiry) 
            expiryTimes.push_back(curve_->timeFromReference(futureExpiryDate));
            DLOG("Added FutureOptionHelper "
                 << data_->name() << " " << QuantLib::io::iso_date(expiryDate) << " " << volQuote->value()
                 << "futureExpiry " << QuantLib::io::iso_date(futureExpiryDate) << " strike " << helper->strike()
                 << " atm = " << helper->atm() << " tau = " << helper->tau()
                 << " marketPrice = " << helper->blackPrice(volQuote->value()));
            if (refCalDate != referenceCalibrationDates.end())
                lastRefCalDate = *refCalDate;
        } else {
            optionActive_[j] = false;
        }
    }

    std::sort(expiryTimes.begin(), expiryTimes.end());
    auto itExpiryTime = unique(expiryTimes.begin(), expiryTimes.end());
    expiryTimes.resize(distance(expiryTimes.begin(), itExpiryTime));

    optionExpiries_ = Array(expiryTimes.size());
    for (Size j = 0; j < expiryTimes.size(); j++)
        optionExpiries_[j] = expiryTimes[j];
}

void CommoditySchwartzModelBuilder::forceRecalculate() {
    forceCalibration_ = true;
    ModelBuilder::forceRecalculate();
    forceCalibration_ = false;
}

} // namespace data
} // namespace ore

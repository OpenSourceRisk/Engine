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

#include <ql/termstructures/volatility/equityfx/blackvoltermstructure.hpp>
#include <ql/math/optimization/levenbergmarquardt.hpp>
#include <ql/quotes/simplequote.hpp>

#include <qle/models/commodityschwartz2fandersenparametrization.hpp>
#include <qle/models/commodityschwartznfconstantparametrization.hpp>
#include <qle/models/commodityschwartznfconstantparametrizationwithseasonality.hpp>
#include <qle/models/commodityschwartznfpiecewiseparametrization.hpp>
#include <qle/models/futureoptionhelper.hpp>

#include <qle/pricingengines/commodityschwartznffutureoptionengine.hpp>

#include <ored/model/commodityschwartz2fandersenmodelbuilder.hpp>
#include <ored/model/commodityschwartz2fandersenmodeldata.hpp>
#include <ored/model/utilities.hpp>
#include <ored/utilities/conventionsbasedfutureexpiry.hpp>
#include <ored/utilities/dategrid.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/parsers.hpp>
#include <ored/utilities/strike.hpp>

using namespace QuantLib;
using namespace QuantExt;
using namespace std;

namespace ore {
namespace data {

CommoditySchwartz2fAndersenModelBuilder::CommoditySchwartz2fAndersenModelBuilder(
                         const QuantLib::ext::shared_ptr<ore::data::Market>& market, const QuantLib::ext::shared_ptr<CommoditySchwartz2fAndersenData>& data,
                         const QuantLib::Currency& baseCcy, const std::string& configuration,
                         const std::string& referenceCalibrationGrid)
    : market_(market), configuration_(configuration), data_(data), referenceCalibrationGrid_(referenceCalibrationGrid),
      baseCcy_(baseCcy) {

    optionActive_ = std::vector<bool>(data_->optionExpiries().size(), false);
    marketObserver_ = QuantLib::ext::make_shared<MarketObserver>();
    QuantLib::Currency ccy = ore::data::parseCurrency(data_->currency());
    string name = data_->name();

    LOG("Start building CommoditySchwartz model with 2-factor Andersen parametrisation for " << name);

    // get market data
    std::string fxCcyPair = ccy.code() + baseCcy_.code();
    fxSpot_ = market_->fxRate(fxCcyPair, configuration_);
    curve_ = market_->commodityPriceCurve(name, configuration_);
    vol_ = market_->commodityVolatility(name, configuration_);

    auto [found, conv] = InstrumentConventions::instance().conventions()->get(data_->name(), Convention::Type::CommodityFuture);
    if(found) {
        futureConvention_ = QuantLib::ext::dynamic_pointer_cast<CommodityFutureConvention>(conv);
        futureExpiryCalc_ = QuantLib::ext::make_shared<ConventionsBasedFutureExpiry>(*futureConvention_);
    }

    // register with market observables except vols
    marketObserver_->registerWith(fxSpot_);
    marketObserver_->registerWith(curve_);

    // register the builder with the vol and the market observer
    registerWith(vol_);
    registerWith(marketObserver_);

    // notify observers of all market data_ changes, not only when not calculated
    alwaysForwardNotifications();

    // build option basket and derive parametrization from it
    if (data_->calibrateSigmaShort() || data_->calibrateSigmaLong() || data_->calibrateRho() || data_->calibrateKappa() || data_->calibrateSeasonality())
        buildOptionBasket();

    Array seasonalityTimes_a, seasonalityValues_a;
    Array periodicSeasonalityTimes, periodicSeasonalityValues;
    
    if (data_->seasonalityParamType()  == ParamType::Constant ){
        QL_REQUIRE(data_->seasonalityTimes().size() == 0, "seasonality time grid size 0 expected");
        QL_REQUIRE(data_->seasonalityValues().size() == 1, "initial seasonality grid size 1 expected");
        seasonalityValues_a = Array(data_->seasonalityValues().begin(), data_->seasonalityValues().end());
    } else {
        if (data_->calibrateSeasonality()) { // override
            QL_REQUIRE(optionExpiries_.size() > 0, "optionExpiries is empty");
            // the last expiry is taken, as a(T) is calibrated not \int_{0}^T \sigma_{T-1}(u)du
            seasonalityTimes_a = Array(optionExpiries_.begin(), optionExpiries_.end()); 
            seasonalityValues_a = Array(seasonalityTimes_a.size(), data_->seasonalityValues().front()); // initial guess
        } else {
            // use input time grid and input alpha array otherwise
            seasonalityTimes_a = Array(data_->seasonalityTimes().begin(), data_->seasonalityTimes().end());
            seasonalityValues_a = Array(data_->seasonalityValues().begin(), data_->seasonalityValues().end());
            QL_REQUIRE(seasonalityValues_a.size() == seasonalityTimes_a.size(), "seasonality grids do not match");
        }
        if (data_->periodicExtrapolation()) {
            DLOG("CommoditySchwartzModelBuilder: periodicExtrapolation is enabled");
            DLOG("CommoditySchwartzModelBuilder: periodPillars=" << data_->periodPillars() << " periodLength=" << data_->periodLength());
            Size n = data_->periodPillars();
            QL_REQUIRE(optionExpiries_.size() >= n,
                       "CommoditySchwartzModelBuilder: periodPillars=" << n << " but only " << optionExpiries_.size()
                                                                      << " active option expiries");
            periodicSeasonalityTimes = Array(optionExpiries_.begin(), optionExpiries_.begin() + n);
            if (!periodicSeasonalityTimes.empty() && periodicSeasonalityTimes.back() > data_->periodLength() + 0.01)
                WLOG("CommoditySchwartzModelBuilder " << data_->name() << ": period pillar span "
                                                      << periodicSeasonalityTimes.back() << " exceeds periodLength "
                                                      << data_->periodLength()
                                                      << "; pillars beyond periodLength are unreachable");
            const auto& iv = data_->periodicInitialValues();
            periodicSeasonalityValues = iv.empty() ? Array(n, 0.0) : Array(iv.begin(), iv.end());
            QL_REQUIRE(periodicSeasonalityValues.size() == n,
                       "CommoditySchwartzModelBuilder: periodicInitialValues size mismatch");
        }
    }
    //TODO: intoduce also other parametrizations, e.g. constant, piecewise
    QL_REQUIRE(data_->seasonalityParamType() == ParamType::Piecewise, 
               "CommoditySchwartz2fAndersenModelBuilder only supports Piecewise seasonality parametrization");
    parametrization_ = QuantLib::ext::make_shared<QuantExt::CommoditySchwartz2fAndersenParametrization>(ccy, name, curve_, fxSpot_,
                                                                                                    data_->sigmaShortValue(),
                                                                                                    data_->sigmaLongValue(),
                                                                                                    data_->rhoValue(), 
                                                                                                    data_->kappaValue(),
                                                                                                    seasonalityTimes_a, 
                                                                                                    seasonalityValues_a, 
                                                                                                    data_->periodicExtrapolation(),
                                                                                                    periodicSeasonalityTimes,
                                                                                                    data_->periodLength(),
                                                                                                    periodicSeasonalityValues,
                                                                                                    data_->driftFreeState());
    model_ = QuantLib::ext::make_shared<QuantExt::CommoditySchwartzNfModel>(parametrization_);
    params_ = model_->params();
}

QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartzNfModel> CommoditySchwartz2fAndersenModelBuilder::model() const {
    calculate();
    return model_;
}

Real CommoditySchwartz2fAndersenModelBuilder::error() const {
    calculate();
    return error_;
}

QuantLib::ext::shared_ptr<QuantExt::CommoditySchwartz2fAndersenParametrization> CommoditySchwartz2fAndersenModelBuilder::parametrization() const {
    calculate();
    return parametrization_;
}
std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> CommoditySchwartz2fAndersenModelBuilder::optionBasket() const {
    calculate();
    return optionBasket_;
}

bool CommoditySchwartz2fAndersenModelBuilder::requiresRecalibration() const {
    return (data_->calibrateSigmaShort() || data_->calibrateSigmaLong() || data_->calibrateRho() || data_->calibrateKappa()) &&
           (volSurfaceChanged(false) || marketObserver_->hasUpdated(false) || forceCalibration_);
}

void CommoditySchwartz2fAndersenModelBuilder::performCalculations() const {
    if (requiresRecalibration()) {
        DLOG("COM model requires recalibration");
        buildOptionBasket();
    }
}

void CommoditySchwartz2fAndersenModelBuilder::setCalibrationDone() const {
    // reset market observer updated flag
    marketObserver_->hasUpdated(true);
    // update vol cache
    volSurfaceChanged(true);
}

Real CommoditySchwartz2fAndersenModelBuilder::optionStrike(const Size j) const {
    ore::data::Strike strike = ore::data::parseStrike(data_->optionStrikes()[j]);
    Real strikeValue;
    // TODO: Extend strike type coverage
    if (strike.type == ore::data::Strike::Type::ATMF){
        auto futureExpiryDate = futureExpiry(j);
        strikeValue = curve_->price(futureExpiryDate, true);
        DLOG("ATMF strike for option expiry " << QuantLib::io::iso_date(optionExpiry(j)) << " and future expiry "
                                              << QuantLib::io::iso_date(futureExpiryDate) << " is " << strikeValue);
    }
    else if (strike.type == ore::data::Strike::Type::Absolute)
        strikeValue = strike.value;
    else
        QL_FAIL("strike type ATMF or Absolute expected");
    return strikeValue;
}


Date CommoditySchwartz2fAndersenModelBuilder::optionExpiry(const Size j) const {
    QuantLib::Date today = Settings::instance().evaluationDate();
    auto expiry = parseExpiry(data_->optionExpiries()[j]);
    if (auto tenor = QuantLib::ext::dynamic_pointer_cast<ore::data::ExpiryPeriod>(expiry)) {
        return today + tenor->expiryPeriod();
    } else if (auto date = QuantLib::ext::dynamic_pointer_cast<ore::data::ExpiryDate>(expiry)) {
        return date->expiryDate();
    } else if (auto fcExpiry = QuantLib::ext::dynamic_pointer_cast<ore::data::FutureContinuationExpiry>(expiry)) {
        QL_REQUIRE(futureConvention_ != nullptr && futureExpiryCalc_ != nullptr,
                   "No commodity future convention found for "
                       << data_->name()
                       << " to calculate future expiry from continuation expiry, please add convention or use "
                          "pillars or explict dates for calibration");
        QuantLib::Natural rollDays = 0;
        return QuantExt::futureExpiryFromContinuationIndex(today, fcExpiry->expiryIndex(), futureExpiryCalc_,
                                                           futureConvention_->optionContinuationMappings(),
                                                           futureConvention_->calendar(), rollDays, true);
    } else {
        QL_FAIL("Expiry type ExpiryPeriod, ExpiryDate or FutureContinuationExpiry expected");
    }
}

Date CommoditySchwartz2fAndersenModelBuilder::futureExpiry(const Size j) const {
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

bool CommoditySchwartz2fAndersenModelBuilder::volSurfaceChanged(const bool updateCache) const {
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

void CommoditySchwartz2fAndersenModelBuilder::buildOptionBasket() const {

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
            expiryTimes.push_back(curve_->timeFromReference(helper->option()->exercise()->date(0)));
            DLOG("Added FutureOptionHelper " << data_->name() << " " << QuantLib::io::iso_date(expiryDate) << " "
                                             << volQuote->value());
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

void CommoditySchwartz2fAndersenModelBuilder::forceRecalculate() {
    forceCalibration_ = true;
    ModelBuilder::forceRecalculate();
    forceCalibration_ = false;
}

} // namespace data
} // namespace ore

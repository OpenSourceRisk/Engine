/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 Copyright (C) 2023 Skandinaviska Enskilda Banken AB (publ)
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

#include <ored/marketdata/curvespecparser.hpp>
#include <ored/marketdata/fxvolcurve.hpp>
#include <ored/configuration/fxvolcurveconfig.hpp>
#include <ored/marketdata/structuredcurveerror.hpp>
#include <ored/marketdata/volsurfacebuilder.hpp>
#include <ored/utilities/indexparser.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/indexes/fxindex.hpp>
#include <qle/models/carrmadanarbitragecheck.hpp>
#include <qle/termstructures/blackdeltautilities.hpp>
#include <qle/termstructures/blackinvertedvoltermstructure.hpp>
#include <qle/termstructures/blacktriangulationatmvol.hpp>
#include <qle/termstructures/blackvolsurfaceabsolute.hpp>
#include <qle/termstructures/blackvolsurfacebfrr.hpp>
#include <qle/termstructures/blackvolsurfacedelta.hpp>
#include <qle/termstructures/blackvolsurfacesvi.hpp>
#include <qle/termstructures/fxblackvolsurface.hpp>
#include <qle/termstructures/svimodeltraits.hpp>

#include <ql/termstructures/volatility/equityfx/blackconstantvol.hpp>
#include <ql/termstructures/volatility/equityfx/blackvariancecurve.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>

#include <string.h>
#include <algorithm>

using namespace QuantLib;
using namespace std;

namespace {

// utility to get a handle out of a Curve object
template <class T, class K> Handle<T> getHandle(const string& spec, const map<string, QuantLib::ext::shared_ptr<K>>& m) {
    auto it = m.find(spec);
    QL_REQUIRE(it != m.end(), "FXVolCurve: Can't find spec " << spec);
    return it->second->handle(spec);
}

} // namespace

namespace ore {
namespace data {

// second ctor
FXVolCurve::FXVolCurve(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                       const CurveConfigurations& curveConfigs, const FXTriangulation& fxSpots,
                       const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves,
                       const std::map<string, QuantLib::ext::shared_ptr<FXVolCurve>>& fxVols,
                       const map<string, QuantLib::ext::shared_ptr<CorrelationCurve>>& correlationCurves,
                       const bool buildCalibrationInfo, const Market* market) {
    init(asof, spec, loader, curveConfigs, fxSpots, yieldCurves, fxVols, correlationCurves, buildCalibrationInfo,
         market);
}

QuantExt::FxVolatilityTimeWeighting FXVolCurve::buildTimeWeighting(const Date& asof, const DayCounter& dc) const {
    std::vector<double> weekdayWeights;
    std::vector<std::pair<QuantLib::Calendar, double>> tradingCenters;
    std::map<QuantLib::Date, double> events;

    if (timeWeighting_) {

        weekdayWeights = timeWeighting_->weekdayWeights();

        for (auto const& t : timeWeighting_->tradingCenters()) {
            tradingCenters.push_back(std::make_pair(parseCalendar(t.calendar), t.weight));
        }

        for (auto const& e : timeWeighting_->events()) {
            events[e.date] = e.weight;
        }
    }

    return QuantExt::FxVolatilityTimeWeighting(asof, dc, weekdayWeights, tradingCenters, events);
}

namespace {

// Samples (strike, vol, Option::Call) from a vol surface at given delta/ATM points for each expiry,
// sorted by ascending strike. deltaSamples contains (optionType, delta) pairs where delta is already
// sign-correct for getStrikeFromDelta (negative for puts, positive for calls).
std::tuple<std::vector<std::vector<Real>>, std::vector<std::vector<Real>>,
           std::vector<std::vector<Option::Type>>>
sampleStrikesFromSurface(const std::vector<Date>& dates,
                         const QuantLib::ext::shared_ptr<BlackVolTermStructure>& surface,
                         const DayCounter& dc, const Date& asof, Real spot,
                         const Handle<YieldTermStructure>& domYts,
                         const Handle<YieldTermStructure>& forYts,
                         DeltaVolQuote::DeltaType deltaType, DeltaVolQuote::AtmType atmType,
                         DeltaVolQuote::DeltaType longTermDeltaType, DeltaVolQuote::AtmType longTermAtmType,
                         const Period& switchTenor, const Calendar& cal, bool hasAtm,
                         const std::vector<std::pair<Option::Type, Real>>& deltaSamples) {
    Date switchDate = (switchTenor == 0 * Days) ? Date::maxDate() : cal.advance(asof, switchTenor);

    std::vector<std::vector<Real>> strikes, vols;
    std::vector<std::vector<Option::Type>> optionTypes;

    for (Size i = 0; i < dates.size(); ++i) {
        Real t = dc.yearFraction(asof, dates[i]);
        Real domDisc = domYts->discount(dates[i]);
        Real forDisc = forYts->discount(dates[i]);
        DeltaVolQuote::DeltaType effDt = dates[i] <= switchDate ? deltaType : longTermDeltaType;
        DeltaVolQuote::AtmType effAt = dates[i] <= switchDate ? atmType : longTermAtmType;

        std::vector<std::tuple<Real, Real, Option::Type>> samples;
        if (hasAtm) {
            Real K = QuantExt::getAtmStrike(effDt, effAt, spot, domDisc, forDisc, surface, t);
            samples.emplace_back(K, surface->blackVol(t, K), Option::Call);
        }
        for (auto const& [optType, delta] : deltaSamples) {
            Real K = QuantExt::getStrikeFromDelta(optType, delta, effDt, spot, domDisc, forDisc, surface, t);
            samples.emplace_back(K, surface->blackVol(t, K), Option::Call);
        }
        std::sort(samples.begin(), samples.end(),
                  [](const auto& a, const auto& b) { return std::get<0>(a) < std::get<0>(b); });

        std::vector<Real> ks, vs;
        std::vector<Option::Type> os;
        for (auto const& s : samples) {
            ks.push_back(std::get<0>(s));
            vs.push_back(std::get<1>(s));
            os.push_back(std::get<2>(s));
        }
        strikes.push_back(ks);
        vols.push_back(vs);
        optionTypes.push_back(os);
    }
    return {strikes, vols, optionTypes};
}

// A pillar of an FX vol surface: the quoted expiry, its pillar date and the expiry token used in the quote names
struct FxVolPillar {
    QuantLib::ext::shared_ptr<ore::data::Expiry> expiry;
    Date date;
    string token;
};

// A tenor maps to calendar.advance(asof, tenor) as before date expiries existed, a date or datetime is used as given
Date fxVolPillarDate(const ore::data::Expiry& expiry, const Date& asof, const Calendar& calendar) {
    if (auto p = dynamic_cast<const ore::data::ExpiryPeriod*>(&expiry))
        return calendar.advance(asof, p->expiryPeriod());
    if (auto d = dynamic_cast<const ore::data::ExpiryDate*>(&expiry))
        return d->expiryDate();
    QL_FAIL("FX vol expiry '" << expiry << "' must be a tenor or a date");
}

FxVolPillar fxVolPillar(const QuantLib::ext::shared_ptr<ore::data::Expiry>& expiry, const string& token,
                        const Date& asof, const Calendar& calendar) {
    return {expiry, fxVolPillarDate(*expiry, asof, calendar), token};
}

// Orders pillars by date, equal dates by tenor, or by token where tenors do not compare (e.g. 1M and 30D) or one
// expiry is a date, drops pillars at or before the asof and of pillars with equal dates keeps the last
void sortAndDropExpired(std::vector<FxVolPillar>& pillars, const Date& asof, const string& curveId) {
    std::stable_sort(pillars.begin(), pillars.end(), [](const FxVolPillar& a, const FxVolPillar& b) {
        if (a.date != b.date)
            return a.date < b.date;
        auto pa = QuantLib::ext::dynamic_pointer_cast<ore::data::ExpiryPeriod>(a.expiry);
        auto pb = QuantLib::ext::dynamic_pointer_cast<ore::data::ExpiryPeriod>(b.expiry);
        if (pa && pb) {
            try {
                return pa->expiryPeriod() < pb->expiryPeriod();
            } catch (...) {
            }
        }
        return a.token < b.token;
    });
    std::vector<FxVolPillar> kept;
    for (Size i = 0; i < pillars.size(); ++i) {
        const FxVolPillar& p = pillars[i];
        if (p.date <= asof) {
            LOG("FXVolCurve " << curveId << ": expiry " << p.token << " is not after the asof, ignored");
        } else if (i + 1 < pillars.size() && pillars[i + 1].date == p.date) {
            LOG("FXVolCurve " << curveId << ": expiry " << p.token << " has the same date as expiry "
                              << pillars[i + 1].token << ", ignored");
        } else {
            kept.push_back(p);
        }
    }
    pillars.swap(kept);
}

// Pillars of the explicitly configured expiries, sorted, de-duplicated and filtered in FXVolCurve::init()
std::vector<FxVolPillar> configuredPillars(const std::vector<string>& expiries, const Date& asof,
                                           const Calendar& calendar) {
    std::vector<FxVolPillar> pillars;
    for (auto const& e : expiries)
        pillars.push_back(fxVolPillar(ore::data::parseExpiry(e), e, asof, calendar));
    return pillars;
}

bool hasExpiry(const std::vector<FxVolPillar>& pillars, const ore::data::Expiry& expiry) {
    return std::any_of(pillars.begin(), pillars.end(), [&expiry](const FxVolPillar& p) { return *p.expiry == expiry; });
}

Size pillarIndex(const std::vector<FxVolPillar>& pillars, const ore::data::Expiry& expiry) {
    return std::find_if(pillars.begin(), pillars.end(), [&expiry](const FxVolPillar& p) { return *p.expiry == expiry; }) -
           pillars.begin();
}

// Logs a warning for, or with enforce fails on, each pair of consecutive pillars whose ATM total variance decreases
void checkAtmVariance(const string& curveId, const Date& asof, const std::vector<Date>& dates,
                      const std::vector<string>& names, const std::vector<Real>& atmVols, const DayCounter& dc,
                      bool enforce) {
    for (Size i = 1; i < dates.size(); ++i) {
        Real v0 = atmVols[i - 1] * atmVols[i - 1] * dc.yearFraction(asof, dates[i - 1]);
        Real v1 = atmVols[i] * atmVols[i] * dc.yearFraction(asof, dates[i]);
        if (v1 >= v0)
            continue;
        std::ostringstream msg;
        msg << "ATM total variance decreases from " << v0 << " at " << names[i - 1] << " to " << v1 << " at "
            << names[i];
        QL_REQUIRE(!enforce, "FXVolCurve " << curveId << ": variance must be non-decreasing, " << msg.str());
        StructuredCurveWarningMessage(curveId, "Decreasing ATM total variance",
                                      msg.str() + ", set EnforceMonotoneVariance to reject it")
            .log();
    }
}

} // anonymous namespace

void FXVolCurve::buildSmileDeltaCurve(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                                      QuantLib::ext::shared_ptr<FXVolatilityCurveConfig> config, const FXTriangulation& fxSpots,
                                      const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {
    vector<std::pair<Real, string>> putDeltas, callDeltas;
    bool hasATM = false;

    for (auto const& delta : config->deltas()) {
        DeltaString d(delta);
        if (d.isAtm())
            hasATM = true;
        else if (d.isPut())
            putDeltas.push_back(std::make_pair(d.delta(), delta));
        else if (d.isCall())
            callDeltas.push_back(std::make_pair(d.delta(), delta));
    }

    Calendar cal = config->calendar();

    // sort puts 10P, 15P, 20P, ... and calls 45C, 40C, 35C, ... (notice put deltas have a negative sign)
    auto comp = [](const std::pair<Real, string>& x, const std::pair<Real, string>& y) { return x.first > y.first; };
    std::sort(putDeltas.begin(), putDeltas.end(), comp);
    std::sort(callDeltas.begin(), callDeltas.end(), comp);

    vector<Date> dates;
    vector<string> expiryTokens;
    Matrix blackVolMatrix;

    string base = "FX_OPTION/RATE_LNVOL/" + sourceCcy_ + "/" + targetCcy_ + "/";

    // build quote names
    std::vector<std::string> deltaNames;
    for (auto const& d : putDeltas) {
        deltaNames.push_back(d.second);
    }
    if (hasATM) {
        deltaNames.push_back("ATM");
    }
    for (auto const& d : callDeltas) {
        deltaNames.push_back(d.second);
    }

    if (expiriesWildcard_) {

        // we save relevant delta quotes to avoid looping twice
        std::vector<QuantLib::ext::shared_ptr<MarketDatum>> data;
        std::vector<FxVolPillar> pillars;
        // get list of possible expiries
        std::ostringstream ss;
        ss << MarketDatum::InstrumentType::FX_OPTION << "/RATE_LNVOL/" << spec.unitCcy()<< "/"
            << spec.ccy()<< "/*";
        Wildcard w(ss.str());
        for (const auto& md : loader.get(w, asof)) {
            QL_REQUIRE(md->asofDate() == asof, "MarketDatum asofDate '" << md->asofDate() << "' <> asof '" << asof << "'");
            QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
            QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to FXOptionQuote");
            QL_REQUIRE(q->unitCcy() == spec.unitCcy(),
                "FXOptionQuote unit ccy '" << q->unitCcy() << "' <> FXVolatilityCurveSpec unit ccy '" << spec.unitCcy() << "'");
            QL_REQUIRE(q->ccy() == spec.ccy(),
                "FXOptionQuote ccy '" << q->ccy() << "' <> FXVolatilityCurveSpec ccy '" << spec.ccy() << "'");
            Strike s = parseStrike(q->strike());
            if (s.type == Strike::Type::DeltaCall || s.type == Strike::Type::DeltaPut || s.type == Strike::Type::ATM) {
                vector<string> tokens;
                boost::split(tokens, md->name(), boost::is_any_of("/"));
                QL_REQUIRE(tokens.size() == 6, "6 tokens expected in " << md->name());
                if (expiriesWildcard_->matches(tokens[4])) {
                    data.push_back(md);
                    if (!hasExpiry(pillars, *q->optionExpiry()))
                        pillars.push_back(fxVolPillar(q->optionExpiry(), tokens[4], asof, cal));
                }
            }
        }
        sortAndDropExpired(pillars, asof, spec.name());

        // we try to find all necessary quotes for each expiry
        vector<Size> validExpiryIdx;
        Matrix tmpMatrix(pillars.size(), config->deltas().size());
        for (Size i = 0; i < pillars.size(); i++) {
            string e = pillars[i].token;
            for (Size j = 0; j < deltaNames.size(); ++j) {
                string qs = base + e + "/" + deltaNames[j];
                QuantLib::ext::shared_ptr<MarketDatum> md;
                for (auto& m : data) {
                    if (m->name() == qs) {
                        md = m;
                        break;
                    }
                }
                QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
                if (!q) {
                    DLOG("missing " << qs << ", expiry " << e << " will be excluded");
                    break;
                }
                tmpMatrix[i][j] = q->quote()->value();
                // if we have found all the quotes then this is a valid expiry
                if (j == deltaNames.size() - 1) {
                    dates.push_back(pillars[i].date);
                    expiries_.push_back(pillars[i].expiry);
                    expiryTokens.push_back(pillars[i].token);
                    validExpiryIdx.push_back(i);
                }
            }
        }

        QL_REQUIRE(validExpiryIdx.size() > 0, "no valid FxVol expiries found");
        DLOG("found " << validExpiryIdx.size() << " valid expiries:");
        for (auto& e : validExpiryIdx)
            DLOG(*pillars[e].expiry);
        // we build a matrix with just the valid expiries
        blackVolMatrix = Matrix(validExpiryIdx.size(), config->deltas().size());
        for (Size i = 0; i < validExpiryIdx.size(); i++) {
            for (Size j = 0; j < deltaNames.size(); ++j) {
                blackVolMatrix[i][j] = tmpMatrix[validExpiryIdx[i]][j];
            }
        }

    } else {
        auto pillars = configuredPillars(expiriesNoDuplicates_, asof, cal);
        sortAndDropExpired(pillars, asof, spec.name());

        blackVolMatrix = Matrix(pillars.size(), config->deltas().size());
        for (Size i = 0; i < pillars.size(); i++) {
            string e = pillars[i].token;
            dates.push_back(pillars[i].date);
            expiries_.push_back(pillars[i].expiry);
            expiryTokens.push_back(pillars[i].token);
            for (Size j = 0; j < deltaNames.size(); ++j) {
                string qs = base + e + "/" + deltaNames[j];
                QuantLib::ext::shared_ptr<MarketDatum> md = loader.get(qs, asof);
                QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
                QL_REQUIRE(q, "quote not found, " << qs);
                blackVolMatrix[i][j] = q->quote()->value();
            }
        }
    }

    QuantExt::InterpolatedSmileSection::InterpolationMethod interp;
    if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Linear)
        interp = QuantExt::InterpolatedSmileSection::InterpolationMethod::Linear;
    else if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Cubic)
        interp = QuantExt::InterpolatedSmileSection::InterpolationMethod::CubicSpline;
    else {
        // SVI variant selected: intermediate delta surface uses Linear
        interp = QuantExt::InterpolatedSmileSection::InterpolationMethod::Linear;
    }

    bool flatExtrapolation = true;
    auto smileExtrapType = parseExtrapolation(config->smileExtrapolation());
    if (smileExtrapType == Extrapolation::UseInterpolator) {
        DLOG("Smile extrapolation switched to using interpolator.");
        flatExtrapolation = false;
    } else if (smileExtrapType == Extrapolation::None) {
        DLOG("Smile extrapolation cannot be turned off on its own so defaulting to flat.");
    } else if (smileExtrapType == Extrapolation::Flat) {
        DLOG("Smile extrapolation has been set to flat.");
    } else {
        DLOG("Smile extrapolation " << smileExtrapType << " not expected so defaulting to flat.");
    }

    // daycounter used for interpolation in time.
    // TODO: push into conventions or config
    DayCounter dc = config->dayCounter();
    if (hasATM) {
        std::vector<string> names;
        std::vector<Real> atmVols;
        for (Size i = 0; i < expiries_.size(); ++i) {
            names.push_back(expiryTokens[i]);
            atmVols.push_back(blackVolMatrix[i][putDeltas.size()]);
        }
        checkAtmVariance(spec.name(), asof, dates, names, atmVols, dc, config->enforceMonotoneVariance());
    }
    std::vector<Real> putDeltasNum, callDeltasNum;
    std::transform(putDeltas.begin(), putDeltas.end(), std::back_inserter(putDeltasNum),
                   [](const std::pair<Real, string>& x) { return x.first; });
    std::transform(callDeltas.begin(), callDeltas.end(), std::back_inserter(callDeltasNum),
                   [](const std::pair<Real, string>& x) { return x.first; });
    // Check if SVI interpolation model is requested
    QuantExt::SviParametricVolatility::ModelVariant sviModelVariant;
    bool useSvi = tryParse<QuantExt::SviParametricVolatility::ModelVariant>(config->smileInterpolationStr(), sviModelVariant, parseSviParametricVolatilityModelVariant);

    // Build the delta surface — used directly (non-SVI) or as intermediate for strike conversion (SVI)
    auto deltaSurface = QuantLib::ext::make_shared<QuantExt::BlackVolatilitySurfaceDelta>(
        asof, dates, putDeltasNum, callDeltasNum, hasATM, blackVolMatrix, dc, cal, fxSpot_, domYts_, forYts_,
        deltaType_, atmType_, QuantLib::ext::nullopt, switchTenor_, longTermDeltaType_, longTermAtmType_,
        QuantLib::ext::nullopt, interp, flatExtrapolation);
    deltaSurface->enableExtrapolation();

    if (useSvi) {
        DLOG("FXVolCurve::buildSmileDeltaCurve: SmileInterpolation set to SVI ("
             << config->smileInterpolationStr() << "); intermediate delta surface uses Linear.");

        // Determine delta samples (signed correctly for getStrikeFromDelta)
        std::vector<std::pair<Option::Type, Real>> deltaSamples;
        for (Real pd : putDeltasNum)
            deltaSamples.emplace_back(Option::Put, pd);
        for (Real cd : callDeltasNum)
            deltaSamples.emplace_back(Option::Call, cd);
        auto [strikesSvi, volsSvi, optionTypesSvi] =
            sampleStrikesFromSurface(dates, deltaSurface, dc, asof, fxSpot_->value(), domYts_, forYts_,
                                     deltaType_, atmType_, longTermDeltaType_, longTermAtmType_,
                                     switchTenor_, config->calendar(), hasATM, deltaSamples);

        auto fxSettlementConvention = fxConvention_ ? fxConvention_->settlementConvention() : ext::nullopt;
        vol_ = buildSviSurface("FXVolCurve", asof, dates, strikesSvi, volsSvi, optionTypesSvi,
                               dc, config->calendar(), fxSpot_, spotDays_, spotCalendar_,
                               domYts_, forYts_, sviModelVariant,
                               config->parametricSmileConfiguration(), config->smileInterpolationStr(),
                               QuantExt::ParametricVolatility::MarketQuoteType::ShiftedLognormalVolatility, true,
                               std::move(fxSettlementConvention));
    } else {
        vol_ = deltaSurface;
    }

    vol_->enableExtrapolation();
}

void FXVolCurve::buildSmileBfRrCurve(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                                     QuantLib::ext::shared_ptr<FXVolatilityCurveConfig> config, const FXTriangulation& fxSpots,
                                     const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {

    // collect relevant market data and populate expiries (as per regex or configured list)

    std::vector<FxVolPillar> expiriesTmp;

    std::vector<QuantLib::ext::shared_ptr<FXOptionQuote>> data;
    std::ostringstream ss;
    ss << MarketDatum::InstrumentType::FX_OPTION << "/RATE_LNVOL/" << spec.unitCcy()<< "/"
        << spec.ccy()<< "/*";
    Wildcard w(ss.str());
    for (const auto& md : loader.get(w, asof)) {
        QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
        QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to FXOptionQuote");
        QL_REQUIRE(q->unitCcy() == spec.unitCcy(),
            "FXOptionQuote unit ccy '" << q->unitCcy() << "' <> FXVolatilityCurveSpec unit ccy '" << spec.unitCcy() << "'");
        QL_REQUIRE(q->ccy() == spec.ccy(),
            "FXOptionQuote ccy '" << q->ccy() << "' <> FXVolatilityCurveSpec ccy '" << spec.ccy() << "'");
        Strike s = parseStrike(q->strike());
        if (s.type == Strike::Type::BF || s.type == Strike::Type::RR || s.type == Strike::Type::ATM) {
            vector<string> tokens;
            boost::split(tokens, md->name(), boost::is_any_of("/"));
            QL_REQUIRE(tokens.size() == 6, "6 tokens expected in " << md->name());
            if (expiriesWildcard_ && expiriesWildcard_->matches(tokens[4]) &&
                !hasExpiry(expiriesTmp, *q->optionExpiry()))
                expiriesTmp.push_back(fxVolPillar(q->optionExpiry(), tokens[4], asof, config->calendar()));
            data.push_back(q);
        }
    }

    if (!expiriesWildcard_)
        expiriesTmp = configuredPillars(expiriesNoDuplicates_, asof, config->calendar());
    sortAndDropExpired(expiriesTmp, asof, spec.name());

    // populate quotes

    std::vector<Size> smileDeltas = config->smileDelta();
    std::sort(smileDeltas.begin(), smileDeltas.end());

    std::vector<std::vector<Real>> bfQuotesTmp(expiriesTmp.size(), std::vector<Real>(smileDeltas.size(), Null<Real>()));
    std::vector<std::vector<Real>> rrQuotesTmp(expiriesTmp.size(), std::vector<Real>(smileDeltas.size(), Null<Real>()));
    std::vector<Real> atmQuotesTmp(expiriesTmp.size(), Null<Real>());

    for (auto const& q : data) {
        Size expiryIdx = pillarIndex(expiriesTmp, *q->optionExpiry());
        if (expiryIdx >= expiriesTmp.size())
            continue;
        Strike s = parseStrike(q->strike());
        if (s.type == Strike::Type::ATM) {
            atmQuotesTmp[expiryIdx] = q->quote()->value();
        } else {
            Size deltaIdx = std::distance(smileDeltas.begin(), std::find(smileDeltas.begin(), smileDeltas.end(),
                                                                         static_cast<Size>(s.value + 0.5)));
            if (deltaIdx >= smileDeltas.size())
                continue;
            if (s.type == Strike::Type::BF) {
                bfQuotesTmp[expiryIdx][deltaIdx] = q->quote()->value();
            } else if (s.type == Strike::Type::RR) {
                rrQuotesTmp[expiryIdx][deltaIdx] = q->quote()->value();
            }
        }
    }

    // identify the rows with complete data

    std::vector<bool> dataComplete(expiriesTmp.size(), true);

    for (Size i = 0; i < expiriesTmp.size(); ++i) {
        for (Size j = 0; j < smileDeltas.size(); ++j) {
            if (bfQuotesTmp[i][j] == Null<Real>() || rrQuotesTmp[i][j] == Null<Real>() ||
                atmQuotesTmp[i] == Null<Real>())
                dataComplete[i] = false;
        }
    }

    // if we have an explicitly configured expiry list, we require that the data is complete for all expiries

    if (!expiriesWildcard_) {
        Size i = 0;
        for (auto const& e : expiriesTmp) {
            QL_REQUIRE(dataComplete[i++], "BFRR FX vol surface: incomplete data for expiry " << *e.expiry);
        }
    }

    // build the final quotes for the expiries that have complete data

    std::vector<Date> dates;
    std::vector<string> expiryTokens;
    Size i = 0;
    for (auto const& e : expiriesTmp) {
        if (dataComplete[i++]) {
            expiries_.push_back(e.expiry);
            dates.push_back(e.date);
            expiryTokens.push_back(e.token);
            TLOG("adding expiry " << *e.expiry << " with complete data");
        } else {
            TLOG("removing expiry " << *e.expiry << ", because data is not complete");
        }
    }

    std::vector<std::vector<Real>> bfQuotes(expiries_.size(), std::vector<Real>(smileDeltas.size()));
    std::vector<std::vector<Real>> rrQuotes(expiries_.size(), std::vector<Real>(smileDeltas.size()));
    std::vector<Real> atmQuotes(expiries_.size());

    Size row = 0;
    for (Size i = 0; i < expiriesTmp.size(); ++i) {
        if (!dataComplete[i])
            continue;
        atmQuotes[row] = atmQuotesTmp[i];
        for (Size j = 0; j < smileDeltas.size(); ++j) {
            bfQuotes[row][j] = bfQuotesTmp[i][j];
            rrQuotes[row][j] = rrQuotesTmp[i][j];
        }
        ++row;
    }

    // build BFRR surface

    DLOG("build BFRR fx vol surface with " << expiries_.size() << " expiries and " << smileDeltas.size()
                                           << " delta(s)");

    QuantExt::BlackVolatilitySurfaceBFRR::SmileInterpolation interp;
    if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Linear)
        interp = QuantExt::BlackVolatilitySurfaceBFRR::SmileInterpolation::Linear;
    else if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Cubic)
        interp = QuantExt::BlackVolatilitySurfaceBFRR::SmileInterpolation::Cubic;
    else {
        // SVI variant selected: intermediate BFRR surface uses Linear
        interp = QuantExt::BlackVolatilitySurfaceBFRR::SmileInterpolation::Linear;
    }

    QuantExt::BlackVolatilitySurfaceBFRR::TimeInterpolation interp2;
    if (config->timeInterpolation() == FXVolatilityCurveConfig::TimeInterpolation::V)
        interp2 = QuantExt::BlackVolatilitySurfaceBFRR::TimeInterpolation::V;
    else if (config->timeInterpolation() == FXVolatilityCurveConfig::TimeInterpolation::V2T)
        interp2 = QuantExt::BlackVolatilitySurfaceBFRR::TimeInterpolation::V2T;
    else {
        QL_FAIL("BFRR FX vol surface: invalid time interpolation, expected V, V2T");
    }

    std::vector<Real> smileDeltasScaled;
    std::transform(smileDeltas.begin(), smileDeltas.end(), std::back_inserter(smileDeltasScaled),
                   [](Size d) { return static_cast<Real>(d) / 100.0; });

    // Check if SVI interpolation model is requested
    QuantExt::SviParametricVolatility::ModelVariant sviModelVariant;
    bool useSvi = tryParse<QuantExt::SviParametricVolatility::ModelVariant>(config->smileInterpolationStr(), sviModelVariant, parseSviParametricVolatilityModelVariant);

    // Build the BFRR surface — used directly (non-SVI) or as intermediate for strike conversion (SVI)
    auto fxSettlementConvention = fxConvention_ ? fxConvention_->settlementConvention() : ext::nullopt;
    DayCounter dc = config->dayCounter();
    checkAtmVariance(spec.name(), asof, dates, expiryTokens, atmQuotes, dc, config->enforceMonotoneVariance());
    auto bfrrSurface = QuantLib::ext::make_shared<QuantExt::BlackVolatilitySurfaceBFRR>(
        asof, dates, smileDeltasScaled, bfQuotes, rrQuotes, atmQuotes, dc, config->calendar(),
        fxSpot_, spotDays_, spotCalendar_, domYts_, forYts_, deltaType_, atmType_, switchTenor_,
        longTermDeltaType_, longTermAtmType_, riskReversalInFavorOf_, butterflyIsBrokerStyle_, interp, interp2,
        buildTimeWeighting(asof, dc), config->butterflyErrorTolerance(), fxSettlementConvention);
    bfrrSurface->enableExtrapolation();

    if (useSvi) {
        DLOG("FXVolCurve::buildSmileBfRrCurve: SmileInterpolation set to SVI ("
             << config->smileInterpolationStr() << "); intermediate BFRR surface uses Linear.");

        // Determine delta samples: put and call for each smile delta
        std::vector<std::pair<Option::Type, Real>> deltaSamples;
        for (Real d : smileDeltasScaled) {
            deltaSamples.emplace_back(Option::Put, -d);
            deltaSamples.emplace_back(Option::Call, d);
        }
        auto [strikesSvi, volsSvi, optionTypesSvi] =
            sampleStrikesFromSurface(dates, bfrrSurface, dc, asof, fxSpot_->value(), domYts_, forYts_,
                                     deltaType_, atmType_, longTermDeltaType_, longTermAtmType_,
                                     switchTenor_, config->calendar(), true, deltaSamples);

        vol_ = buildSviSurface("FXVolCurve", asof, dates, strikesSvi, volsSvi, optionTypesSvi,
                               dc, config->calendar(), fxSpot_, spotDays_, spotCalendar_,
                               domYts_, forYts_, sviModelVariant,
                               config->parametricSmileConfiguration(), config->smileInterpolationStr(),
                               QuantExt::ParametricVolatility::MarketQuoteType::ShiftedLognormalVolatility, true,
                               fxSettlementConvention);
    } else {
        vol_ = bfrrSurface;
    }

    vol_->enableExtrapolation();
}

void FXVolCurve::buildVannaVolgaOrATMCurve(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                                           QuantLib::ext::shared_ptr<FXVolatilityCurveConfig> config,
                                           const FXTriangulation& fxSpots,
                                           const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {

    bool isATM = config->dimension() == FXVolatilityCurveConfig::Dimension::ATM;
    Natural smileDelta = 0;
    std::string deltaRr;
    std::string deltaBf;
    if (!isATM) {
        QL_REQUIRE(config->smileDelta().size() == 1,
                   "Exactly one SmileDelta required for VannaVolga Curve (got " << config->smileDelta().size() << ")");
        smileDelta = config->smileDelta().front();
        deltaRr = to_string(smileDelta) + "RR";
        deltaBf = to_string(smileDelta) + "BF";
    }
    // We loop over all market data, looking for quotes that match the configuration
    // every time we find a matching expiry we remove it from the list
    // we replicate this for all 3 types of quotes were applicable.
    Size n = isATM ? 1 : 3; // [0] = ATM, [1] = RR, [2] = BF
    vector<vector<QuantLib::ext::shared_ptr<FXOptionQuote>>> quotes(n);

    QL_REQUIRE(!expiriesWildcard_ || isATM, "wildcards only supported for ATM, Delta, BFRR FxVol Curves");

    Calendar cal = config->calendar();
    vector<vector<FxVolPillar>> expiries;
    // Create the regular expression
    if (!expiriesWildcard_) {
        expiries = vector<vector<FxVolPillar>>(n, configuredPillars(expiriesNoDuplicates_, asof, cal));
    }

    // Load the relevant quotes
    std::vector<QuantLib::ext::shared_ptr<FXOptionQuote>> data;
    std::ostringstream ss;
    ss << MarketDatum::InstrumentType::FX_OPTION << "/RATE_LNVOL/" << spec.unitCcy()<< "/"
        << spec.ccy()<< "/*";
    Wildcard w(ss.str());
    for (const auto& md : loader.get(w, asof)) {

        QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
        QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to FXOptionQuote");
        QL_REQUIRE(q->unitCcy() == spec.unitCcy(),
            "FXOptionQuote unit ccy '" << q->unitCcy() << "' <> FXVolatilityCurveSpec unit ccy '" << spec.unitCcy() << "'");
        QL_REQUIRE(q->ccy() == spec.ccy(),
            "FXOptionQuote ccy '" << q->ccy() << "' <> FXVolatilityCurveSpec ccy '" << spec.ccy() << "'");


        Size idx = 999999;
        if (q->strike() == "ATM")
            idx = 0;
        else if (!isATM && q->strike() == deltaRr)
            idx = 1;
        else if (!isATM && q->strike() == deltaBf)
            idx = 2;

        // silently skip unknown strike strings
        if ((isATM && idx == 0) || (!isATM && idx <= 2)) {
            if (expiriesWildcard_) {
                vector<string> tokens;
                boost::split(tokens, md->name(), boost::is_any_of("/"));
                QL_REQUIRE(tokens.size() == 6, "6 tokens expected in " << md->name());
                if (expiriesWildcard_->matches(tokens[4])) {
                    quotes[idx].push_back(q);
                }
            } else {
                auto it = expiries[idx].begin() + pillarIndex(expiries[idx], *q->optionExpiry());
                if (it != expiries[idx].end()) {
                    // we have a hit
                    quotes[idx].push_back(q);
                    // remove it from the list
                    expiries[idx].erase(it);
                }

                // check if we are done
                // for ATM we just check expiries[0], otherwise we check all 3
                if (expiries[0].empty() && (isATM || (expiries[1].empty() && expiries[2].empty())))
                    break;
            }
        }
    }

    // sort all quotes by pillar date and drop those at or before the asof
    for (Size i = 0; i < n; i++) {
        vector<FxVolPillar> pillars;
        map<string, QuantLib::ext::shared_ptr<FXOptionQuote>> byName;
        for (auto const& q : quotes[i]) {
            pillars.push_back(fxVolPillar(q->optionExpiry(), q->name(), asof, cal));
            byName[q->name()] = q;
        }
        sortAndDropExpired(pillars, asof, spec.name());
        quotes[i].clear();
        for (auto const& p : pillars)
            quotes[i].push_back(byName.at(p.token));
    }

    // Check ATM first
    // Check that we have all the expiries we need
    LOG("FXVolCurve: read " << quotes[0].size() << " ATM vols");
    if (!expiriesWildcard_) {
        QL_REQUIRE(expiries[0].size() == 0,
                   "No ATM quote found for spec " << spec << " with expiry " << *expiries[0].front().expiry);
    }

    QL_REQUIRE(quotes[0].size() > 0, "No ATM quotes found for spec " << spec);
    // No check the rest
    if (!isATM) {
        LOG("FXVolCurve: read " << quotes[1].size() << " RR and " << quotes[2].size() << " BF quotes");
        QL_REQUIRE(expiries[1].size() == 0,
                   "No RR quote found for spec " << spec << " with expiry " << *expiries[1].front().expiry);
        QL_REQUIRE(expiries[2].size() == 0,
                   "No BF quote found for spec " << spec << " with expiry " << *expiries[2].front().expiry);
    }

    // daycounter used for interpolation in time.
    // TODO: push into conventions or config
    DayCounter dc = config->dayCounter();

    // build vol curve
    if (isATM && quotes[0].size() == 1) {
        vol_ = QuantLib::ext::shared_ptr<BlackVolTermStructure>(
            new BlackConstantVol(asof, config->calendar(), quotes[0].front()->quote()->value(), dc));
        expiries_ = {quotes[0].front()->optionExpiry()};
    } else {

        Size numExpiries = quotes[0].size();
        vector<Date> dates(numExpiries);
        vector<vector<Volatility>> vols(n, vector<Volatility>(numExpiries)); // same as above: [0] = ATM, etc.

        for (Size i = 0; i < numExpiries; i++) {
            dates[i] = fxVolPillarDate(*quotes[0][i]->optionExpiry(), asof, cal);
            expiries_.push_back(quotes[0][i]->optionExpiry());
            DLOG("Spec Tenor Vol Variance");
            for (Size idx = 0; idx < n; idx++) {
                vols[idx][i] = quotes[idx][i]->quote()->value();
                Real variance = vols[idx][i] * vols[idx][i] * (dates[i] - asof) / 365.0; // approximate variance
                DLOG(spec << " " << *quotes[0][i]->optionExpiry() << " " << vols[idx][i] << " " << variance);
            }
        }

        bool enforce = config->enforceMonotoneVariance();
        if (!enforce) {
            vector<string> names;
            for (auto const& q : quotes[0])
                names.push_back(q->name());
            checkAtmVariance(spec.name(), asof, dates, names, vols[0], dc, false);
        }

        if (isATM) {
            // ATM, decreasing variance is allowed unless enforceMonotoneVariance is set
            vol_ = QuantLib::ext::shared_ptr<BlackVolTermStructure>(new BlackVarianceCurve(asof, dates, vols[0], dc, enforce));
        } else {
            // Smile
            bool vvFirstApprox = false; // default to VannaVolga second approximation
            if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::VannaVolga1) {
                vvFirstApprox = true;
            }

            vol_ = QuantLib::ext::make_shared<QuantExt::FxBlackVannaVolgaVolatilitySurface>(
                asof, dates, vols[0], vols[1], vols[2], dc, cal, fxSpot_, domYts_, forYts_, enforce, vvFirstApprox,
                atmType_, deltaType_, smileDelta / 100.0, switchTenor_, longTermAtmType_, longTermDeltaType_);
        }
    }
    vol_->enableExtrapolation();
}

void FXVolCurve::buildSmileAbsoluteCurve(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                                         QuantLib::ext::shared_ptr<FXVolatilityCurveConfig> config, const FXTriangulation& fxSpots,
                                         const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {

    // collect relevant market data and populate expiries (as per regex or configured list)
    std::vector<FxVolPillar> expiriesTmp;

    std::vector<QuantLib::ext::shared_ptr<FXOptionQuote>> data;
    std::ostringstream ss;
    ss << MarketDatum::InstrumentType::FX_OPTION << "/RATE_LNVOL/" << spec.unitCcy() << "/" << spec.ccy() << "/*";
    Wildcard w(ss.str());
    for (const auto& md : loader.get(w, asof)) {
        QuantLib::ext::shared_ptr<FXOptionQuote> q = QuantLib::ext::dynamic_pointer_cast<FXOptionQuote>(md);
        QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to FXOptionQuote");
        QL_REQUIRE(q->unitCcy() == spec.unitCcy(), "FXOptionQuote unit ccy '" << q->unitCcy()
                                                                              << "' <> FXVolatilityCurveSpec unit ccy '"
                                                                              << spec.unitCcy() << "'");
        QL_REQUIRE(q->ccy() == spec.ccy(),
                   "FXOptionQuote ccy '" << q->ccy() << "' <> FXVolatilityCurveSpec ccy '" << spec.ccy() << "'");
        Strike s = parseStrike(q->strike());
        if (s.type == Strike::Type::Absolute) {
            vector<string> tokens;
            boost::split(tokens, md->name(), boost::is_any_of("/"));
            QL_REQUIRE(tokens.size() == 6, "6 tokens expected in " << md->name());
            if (expiriesWildcard_ && expiriesWildcard_->matches(tokens[4]) &&
                !hasExpiry(expiriesTmp, *q->optionExpiry()))
                expiriesTmp.push_back(fxVolPillar(q->optionExpiry(), tokens[4], asof, config->calendar()));
            data.push_back(q);
        }
    }

    if (!expiriesWildcard_)
        expiriesTmp = configuredPillars(expiriesNoDuplicates_, asof, config->calendar());
    sortAndDropExpired(expiriesTmp, asof, spec.name());

    // populate quotes
    std::vector<std::map<Real, Real>> strikeQuotesTmp(expiriesTmp.size());

    for (auto const& q : data) {
        Size expiryIdx = pillarIndex(expiriesTmp, *q->optionExpiry());
        if (expiryIdx >= expiriesTmp.size())
            continue;
        Strike s = parseStrike(q->strike());
        // If the strike for expirtIdx does not exist, read in the quote
        if (strikeQuotesTmp[expiryIdx].count(s.value) == 0)
            strikeQuotesTmp[expiryIdx][s.value] = q->quote()->value();
    }

    // identify the expiries with at least one strike quote
    std::vector<bool> dataComplete(expiriesTmp.size(), true);

    for (Size i = 0; i < expiriesTmp.size(); ++i) {
        if (strikeQuotesTmp[i].empty())
            dataComplete[i] = false;
    }

    // if we have an explicitly configured expiry list, we require that there is at least one strike quote for all expiries

    if (!expiriesWildcard_) {
        Size i = 0;
        for (auto const& e : expiriesTmp) {
            QL_REQUIRE(dataComplete[i++], "Absolute FX vol surface: missing data for expiry " << *e.expiry);
        }
    }

    // build the final quotes for the expiries that have complete data
    std::vector<Date> dates;
    Size i = 0;
    for (auto const& e : expiriesTmp) {
        if (dataComplete[i++]) {
            expiries_.push_back(e.expiry);
            dates.push_back(e.date);
            TLOG("adding expiry " << *e.expiry << " with at least one strike quote");
        } else {
            TLOG("removing expiry " << *e.expiry << ", no strike quote found");
        }
    }

    std::vector<std::vector<Real>> strikeQuotes, strikes;
    std::vector<Real> strikeQuote, strike;

    for (Size i = 0; i < expiriesTmp.size(); ++i) {
        if (!dataComplete[i])
            continue;
        for (auto const& quote : strikeQuotesTmp[i]) {
            strike.push_back(quote.first);
            strikeQuote.push_back(quote.second);
        }
        strikeQuotes.push_back(strikeQuote);
        strikes.push_back(strike);
        strikeQuote.clear();
        strike.clear();
    }

    // build Absolute surface

    DLOG("build Absolute fx vol surface with " << expiries_.size() << " expiries");

    // Check if an SVI interpolation model is requested
    QuantExt::SviParametricVolatility::ModelVariant sviModelVariant;
    bool useSvi = tryParse<QuantExt::SviParametricVolatility::ModelVariant>(config->smileInterpolationStr(), sviModelVariant, parseSviParametricVolatilityModelVariant);

    auto fxSettlementConvention = fxConvention_ ? fxConvention_->settlementConvention() : ext::nullopt;

    if (useSvi) {
        DLOG("FXVolCurve: Building SVI surface with model variant " << config->smileInterpolationStr());
        DLOG("FXVolCurve::buildSmileAbsoluteCurve: SmileInterpolation set to SVI variant; non-SVI interpolation ignored.");

        // Build option types: all Call for plain vol quotes (no call/put distinction in FX absolute)
        std::vector<std::vector<Option::Type>> optionTypes;
        for (Size i = 0; i < strikes.size(); ++i) {
            optionTypes.push_back(std::vector<Option::Type>(strikes[i].size(), Option::Call));
        }

        vol_ = buildSviSurface("FXVolCurve", asof, dates, strikes, strikeQuotes, optionTypes,
                               config->dayCounter(), config->calendar(), fxSpot_, spotDays_, spotCalendar_,
                               domYts_, forYts_, sviModelVariant,
                               config->parametricSmileConfiguration(), config->smileInterpolationStr(),
                               QuantExt::ParametricVolatility::MarketQuoteType::ShiftedLognormalVolatility, true,
                               fxSettlementConvention);
    } else {
        QuantExt::BlackVolatilitySurfaceAbsolute::SmileInterpolation interp;
        if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Linear)
            interp = QuantExt::BlackVolatilitySurfaceAbsolute::SmileInterpolation::Linear;
        else if (config->smileInterpolation() == FXVolatilityCurveConfig::SmileInterpolation::Cubic)
            interp = QuantExt::BlackVolatilitySurfaceAbsolute::SmileInterpolation::Cubic;
        else {
            QL_FAIL("Absolute FX vol surface: invalid interpolation, expected Linear, Cubic");
        }

        vol_ = QuantLib::ext::make_shared<QuantExt::BlackVolatilitySurfaceAbsolute>(
            asof, dates, strikes, strikeQuotes, config->dayCounter(), config->calendar(), fxSpot_, spotDays_,
            spotCalendar_, domYts_, forYts_, deltaType_, atmType_, switchTenor_, longTermDeltaType_,
            longTermAtmType_, interp, true, fxSettlementConvention);
    }

    vol_->enableExtrapolation();
}

Handle<QuantExt::CorrelationTermStructure>
getCorrelationCurve(const std::string& index1, const std::string& index2,
                    const map<string, QuantLib::ext::shared_ptr<CorrelationCurve>>& correlationCurves) {
    // straight pair
    auto tmpCorr = correlationCurves.find("Correlation/" + index1 + "&" + index2);
    if (tmpCorr != correlationCurves.end()) {
        return Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
    }
    // inverse pair
    tmpCorr = correlationCurves.find("Correlation/" + index2 + "&" + index1);
    if (tmpCorr != correlationCurves.end()) {
        return Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
    }
    // inverse fx index1
    tmpCorr = correlationCurves.find("Correlation/" + inverseFxIndex(index1) + "&" + index2);
    if (tmpCorr != correlationCurves.end()) {
        Handle<QuantExt::CorrelationTermStructure> h =
            Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
        return Handle<QuantExt::CorrelationTermStructure>(
            QuantLib::ext::make_shared<QuantExt::NegativeCorrelationTermStructure>(h));
    }
    tmpCorr = correlationCurves.find("Correlation/" + index2 + "&" + inverseFxIndex(index1));
    if (tmpCorr != correlationCurves.end()) {
        Handle<QuantExt::CorrelationTermStructure> h =
            Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
        return Handle<QuantExt::CorrelationTermStructure>(
            QuantLib::ext::make_shared<QuantExt::NegativeCorrelationTermStructure>(h));
    }
    // inverse fx index2
    tmpCorr = correlationCurves.find("Correlation/" + index1 + "&" + inverseFxIndex(index2));
    if (tmpCorr != correlationCurves.end()) {
        Handle<QuantExt::CorrelationTermStructure> h =
            Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
        return Handle<QuantExt::CorrelationTermStructure>(
            QuantLib::ext::make_shared<QuantExt::NegativeCorrelationTermStructure>(h));
    }
    tmpCorr = correlationCurves.find("Correlation/" + inverseFxIndex(index2) + "&" + index1);
    if (tmpCorr != correlationCurves.end()) {
        Handle<QuantExt::CorrelationTermStructure> h =
            Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
        return Handle<QuantExt::CorrelationTermStructure>(
            QuantLib::ext::make_shared<QuantExt::NegativeCorrelationTermStructure>(h));
    }
    // both fx indices inverted
    tmpCorr = correlationCurves.find("Correlation/" + inverseFxIndex(index1) + "&" + inverseFxIndex(index2));
    if (tmpCorr != correlationCurves.end()) {
        return Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
    }
    tmpCorr = correlationCurves.find("Correlation/" + inverseFxIndex(index2) + "&" + inverseFxIndex(index1));
    if (tmpCorr != correlationCurves.end()) {
        return Handle<QuantExt::CorrelationTermStructure>(tmpCorr->second->corrTermStructure());
    }

    QL_FAIL("no correlation curve found for " << index1 << ":" << index2);
}

void FXVolCurve::buildATMTriangulated(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                                      QuantLib::ext::shared_ptr<FXVolatilityCurveConfig> config, const FXTriangulation& fxSpots,
                                      const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves,
                                      const map<string, QuantLib::ext::shared_ptr<FXVolCurve>>& fxVols,
                                      const map<string, QuantLib::ext::shared_ptr<CorrelationCurve>>& correlationCurves) {

    DLOG("Triangulating FxVol curve " << config->curveID() << " from baseVols " << config->baseVolatility1() << ":"
                                      << config->baseVolatility2());

    std::string baseCcy;
    QL_REQUIRE(config->baseVolatility1().size() == 6, "invalid ccy pair length for baseVolatility1");
    auto forBase1 = config->baseVolatility1().substr(0, 3);
    auto domBase1 = config->baseVolatility1().substr(3);
    std::string spec1 = "FXVolatility/" + forBase1 + "/" + domBase1 + "/" + config->baseVolatility1();

    bool base1Inverted = false;
    if (forBase1 != sourceCcy_ && forBase1 != targetCcy_) {
        // we invert the pair
        base1Inverted = true;
        std::string tmp = forBase1;
        forBase1 = targetCcy_;
        domBase1 = tmp;

        QL_REQUIRE(forBase1 == sourceCcy_ || forBase1 == targetCcy_,
                   "FxVol: mismatch in the baseVolatility1 " << config->baseVolatility1() << " and Target Pair "
                                                             << sourceCcy_ << targetCcy_);
    }
    baseCcy = domBase1;

    QL_REQUIRE(config->baseVolatility2().size() == 6, "invalid ccy pair length for baseVolatility2");
    auto forBase2 = config->baseVolatility2().substr(0, 3);
    auto domBase2 = config->baseVolatility2().substr(3);
    std::string spec2 = "FXVolatility/" + forBase2 + "/" + domBase2 + "/" + config->baseVolatility2();
    bool base2Inverted = false;

    QL_REQUIRE(forBase2 == baseCcy || domBase2 == baseCcy,
               "baseVolatility2 must share a ccy code with the baseVolatility1");

    if (forBase2 != sourceCcy_ && forBase2 != targetCcy_) {
        // we invert the pair
        std::string tmp = forBase2;
        forBase2 = targetCcy_;
        domBase2 = tmp;
        base2Inverted = true;
    }

    auto tmp = fxVols.find(spec1);
    QL_REQUIRE(tmp != fxVols.end(), "fx vol not found for " << config->baseVolatility1());
    Handle<BlackVolTermStructure> forBaseVol;
    if (base1Inverted) {
        auto h = Handle<BlackVolTermStructure>(tmp->second->volTermStructure());
        if (!h.empty())
            forBaseVol = Handle<BlackVolTermStructure>(QuantLib::ext::make_shared<QuantExt::BlackInvertedVolTermStructure>(h));
    } else {
        forBaseVol = Handle<BlackVolTermStructure>(tmp->second->volTermStructure());
    }
    forBaseVol->enableExtrapolation();

    tmp = fxVols.find(spec2);
    QL_REQUIRE(tmp != fxVols.end(), "fx vol not found for " << config->baseVolatility2());
    Handle<BlackVolTermStructure> domBaseVol;
    if (base2Inverted) {
        auto h = Handle<BlackVolTermStructure>(tmp->second->volTermStructure());
        if (!h.empty())
            domBaseVol = Handle<BlackVolTermStructure>(QuantLib::ext::make_shared<QuantExt::BlackInvertedVolTermStructure>(h));

    } else {
        domBaseVol = Handle<BlackVolTermStructure>(tmp->second->volTermStructure());
    }
    domBaseVol->enableExtrapolation();

    string forIndex = "FX-" + config->fxIndexTag() + "-" + sourceCcy_ + "-" + baseCcy;
    string domIndex = "FX-" + config->fxIndexTag() + "-" + targetCcy_ + "-" + baseCcy;

    Handle<QuantExt::CorrelationTermStructure> rho = getCorrelationCurve(forIndex, domIndex, correlationCurves);

    vol_ = QuantLib::ext::make_shared<QuantExt::BlackTriangulationATMVolTermStructure>(forBaseVol, domBaseVol, rho);
    vol_->enableExtrapolation();
}

void FXVolCurve::init(Date asof, FXVolatilityCurveSpec spec, const Loader& loader,
                      const CurveConfigurations& curveConfigs, const FXTriangulation& fxSpots,
                      const map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves,
                      const std::map<string, QuantLib::ext::shared_ptr<FXVolCurve>>& fxVols,
                      const map<string, QuantLib::ext::shared_ptr<CorrelationCurve>>& correlationCurves,
                      const bool buildCalibrationInfo, const Market* market) {
    try {

        const QuantLib::ext::shared_ptr<FXVolatilityCurveConfig>& config = curveConfigs.fxVolCurveConfig(spec.curveConfigID());
        QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();

        QL_REQUIRE(config->dimension() == FXVolatilityCurveConfig::Dimension::ATM ||
                       config->dimension() == FXVolatilityCurveConfig::Dimension::ATMTriangulated ||
                       config->dimension() == FXVolatilityCurveConfig::Dimension::SmileVannaVolga ||
                       config->dimension() == FXVolatilityCurveConfig::Dimension::SmileDelta ||
                       config->dimension() == FXVolatilityCurveConfig::Dimension::SmileBFRR ||
                       config->dimension() == FXVolatilityCurveConfig::Dimension::SmileAbsolute,
                   "Unknown FX curve building dimension");

        expiriesWildcard_ = getUniqueWildcard(config->expiries());

        // remove expiries that would lead to duplicate expiry dates (keep the later expiry in this case)

        if (expiriesWildcard_) {
            DLOG("expiry wildcard is used: " << expiriesWildcard_->pattern());
        } else {
            std::vector<std::tuple<std::string, QuantLib::ext::shared_ptr<Expiry>, Date>> tmp;
            for (auto const& e : config->expiries()) {
                auto p = parseExpiry(e);
                Date d = fxVolPillarDate(*p, asof, config->calendar());
                if (d <= asof) {
                    LOG("FXVolCurve " << spec.name() << ": expiry " << e << " is not after the asof, ignored");
                    continue;
                }
                tmp.push_back(std::make_tuple(e, p, d));
            }
            std::sort(tmp.begin(), tmp.end(),
                      [](const std::tuple<std::string, QuantLib::ext::shared_ptr<Expiry>, Date>& a,
                         const std::tuple<std::string, QuantLib::ext::shared_ptr<Expiry>, Date>& b) -> bool {
                          if (std::get<2>(a) == std::get<2>(b)) {
                              try {
                                  // equal dates => compare periods (might throw!)
                                  auto pa = QuantLib::ext::dynamic_pointer_cast<ExpiryPeriod>(std::get<1>(a));
                                  auto pb = QuantLib::ext::dynamic_pointer_cast<ExpiryPeriod>(std::get<1>(b));
                                  QL_REQUIRE(pa && pb, "not both tenors");
                                  return pa->expiryPeriod() < pb->expiryPeriod();
                              } catch (...) {
                                  // period comparison not possible => compare the strings
                                  return std::get<0>(a) < std::get<0>(b);
                              }
                          }
                          // different dates => compare them
                          return std::get<2>(a) < std::get<2>(b);
                      });
            Date lastDate = Date::maxDate();
            for (Size i = tmp.size(); i > 0; --i) {
                if (std::get<2>(tmp[i - 1]) == lastDate)
                    continue;
                expiriesNoDuplicates_.insert(expiriesNoDuplicates_.begin(), std::get<0>(tmp[i - 1]));
                lastDate = std::get<2>(tmp[i - 1]);
            }

            DLOG("expiries in configuration:")
            for (auto const& e : config->expiries()) {
                DLOG(e);
            }

            DLOG("expiries after removing duplicate expiry dates and sorting:");
            for (auto const& e : expiriesNoDuplicates_) {
                DLOG(e);
            }
        }

        QL_REQUIRE(config->dimension() == FXVolatilityCurveConfig::Dimension::ATMTriangulated || expiriesWildcard_ ||
                       !expiriesNoDuplicates_.empty(),
                   "no expiries after removing duplicate expiry dates");

        std::vector<std::string> tokens;
        boost::split(tokens, config->fxSpotID(), boost::is_any_of("/"));
        QL_REQUIRE(tokens.size() == 3, "Expected 3 tokens in fx spot id '" << config->fxSpotID() << "'");
        sourceCcy_ = tokens[1];
        targetCcy_ = tokens[2];

        atmType_ = DeltaVolQuote::AtmType::AtmDeltaNeutral;
        deltaType_ = DeltaVolQuote::DeltaType::Spot;
        switchTenor_ = 2 * Years;
        longTermAtmType_ = DeltaVolQuote::AtmType::AtmDeltaNeutral;
        longTermDeltaType_ = DeltaVolQuote::DeltaType::Fwd;
        riskReversalInFavorOf_ = Option::Call;
        butterflyIsBrokerStyle_ = true;
        spotDays_ = 2;
        string calTmp = sourceCcy_ + "," + targetCcy_;
        spotCalendar_ = parseCalendar(calTmp);

        if (config->conventionsID() == "") {
            WLOG("no fx option conventions given in fxvol curve config for " << spec.curveConfigID()
                                                                             << ", assuming defaults");
        } else {
            auto fxOptConv = QuantLib::ext::dynamic_pointer_cast<FxOptionConvention>(conventions->get(config->conventionsID()));
            QL_REQUIRE(fxOptConv,
                       "unable to cast convention '" << config->conventionsID() << "' into FxOptionConvention");
            QuantLib::ext::shared_ptr<FXConvention> fxConv;
            if (!fxOptConv->fxConventionID().empty()) {
                fxConvention_ = ext::dynamic_pointer_cast<FXConvention>(conventions->get(fxOptConv->fxConventionID()));
                QL_REQUIRE(fxConvention_, "unable to cast convention '" << fxOptConv->fxConventionID()
                    << "', from FxOptionConvention '" << config->conventionsID() << "' into FXConvention");
            }
            atmType_ = fxOptConv->atmType();
            deltaType_ = fxOptConv->deltaType();
            longTermAtmType_ = fxOptConv->longTermAtmType();
            longTermDeltaType_ = fxOptConv->longTermDeltaType();
            switchTenor_ = fxOptConv->switchTenor();
            riskReversalInFavorOf_ = fxOptConv->riskReversalInFavorOf();
            butterflyIsBrokerStyle_ = fxOptConv->butterflyIsBrokerStyle();
            if (fxConvention_) {
                spotDays_ = fxConvention_->spotDays();
                spotCalendar_ = fxConvention_->advanceCalendar();
            }
        }

        if (!config->timeWeighting().empty() && conventions->has(config->timeWeighting())) {
            auto tmp = QuantLib::ext::dynamic_pointer_cast<FxOptionTimeWeightingConvention>(
                conventions->get(config->timeWeighting()));
            QL_REQUIRE(tmp, "unable to cast convention '" << config->timeWeighting()
                                                          << "' to FxOptionTimeWeightingConvention");
            timeWeighting_ = *tmp;
        }

        auto spotSpec = QuantLib::ext::dynamic_pointer_cast<FXSpotSpec>(parseCurveSpec(config->fxSpotID()));
        QL_REQUIRE(spotSpec != nullptr,
                   "could not parse '" << config->fxSpotID() << "' to FXSpotSpec, expected FX/CCY1/CCY2");
        fxSpot_ = fxSpots.getQuote(spotSpec->unitCcy() + spotSpec->ccy());

        if (!config->fxDomesticYieldCurveID().empty() || !config->fxForeignYieldCurveID().empty()) {

            /* If at least one curve is specified and the other is empty, we populate the empty one with the inccy
               discount curve. This is for cases like EUR-USD where we leave the USD discount curve empty in the
               EUR-IN-USD curve config and fill it in dynamically with the inccy USD discount curve. The same has
               to be done for fx vol surfaces to get consistent fx forwards. */

            if (!config->fxDomesticYieldCurveID().empty()) {
                domYts_ = getHandle<YieldTermStructure>(config->fxDomesticYieldCurveID(), yieldCurves);
            } else {
                domYts_ = market->discountCurve(spotSpec->ccy(), Market::inCcyConfiguration);
            }

            if (!config->fxForeignYieldCurveID().empty()) {
                forYts_ = getHandle<YieldTermStructure>(config->fxForeignYieldCurveID(), yieldCurves);
            } else {
                forYts_ = market->discountCurve(spotSpec->unitCcy(), Market::inCcyConfiguration);
            }
        }

        if (config->dimension() == FXVolatilityCurveConfig::Dimension::SmileDelta) {
            buildSmileDeltaCurve(asof, spec, loader, config, fxSpots, yieldCurves);
        } else if (config->dimension() == FXVolatilityCurveConfig::Dimension::SmileBFRR) {
            buildSmileBfRrCurve(asof, spec, loader, config, fxSpots, yieldCurves);
        } else if (config->dimension() == FXVolatilityCurveConfig::Dimension::ATMTriangulated) {
            buildATMTriangulated(asof, spec, loader, config, fxSpots, yieldCurves, fxVols, correlationCurves);
        } else if (config->dimension() == FXVolatilityCurveConfig::Dimension::SmileAbsolute) {
            buildSmileAbsoluteCurve(asof, spec, loader, config, fxSpots, yieldCurves);
        } else {
            buildVannaVolgaOrATMCurve(asof, spec, loader, config, fxSpots, yieldCurves);
        }

        // build calibration info

        if (buildCalibrationInfo) {

            DLOG("Building calibration info for fx vol surface");

            if (domYts_.empty() || forYts_.empty()) {
                WLOG("no domestic / foreign yield curves given in fx vol curve config for "
                     << spec.curveConfigID() << ", skip building calibration info");
                return;
            }

            ReportConfig rc = effectiveReportConfig(curveConfigs.reportConfigFxVols(), config->reportConfig());

            bool reportOnDeltaGrid = *rc.reportOnDeltaGrid();
            bool reportOnMoneynessGrid = *rc.reportOnMoneynessGrid();
            std::vector<Real> moneyness = *rc.moneyness();
            std::vector<std::string> deltas = *rc.deltas();
            std::vector<Period> expiries = *rc.expiries();

            calibrationInfo_ = QuantLib::ext::make_shared<FxEqCommVolCalibrationInfo>();

            calibrationInfo_->dayCounter = config->dayCounter().empty() ? "na" : config->dayCounter().name();
            calibrationInfo_->calendar = config->calendar().empty() ? "na" : config->calendar().name();
            calibrationInfo_->atmType = ore::data::to_string(atmType_);
            calibrationInfo_->deltaType = ore::data::to_string(deltaType_);
            calibrationInfo_->longTermAtmType = ore::data::to_string(longTermAtmType_);
            calibrationInfo_->longTermDeltaType = ore::data::to_string(longTermDeltaType_);
            calibrationInfo_->switchTenor = ore::data::to_string(switchTenor_);
            calibrationInfo_->riskReversalInFavorOf = riskReversalInFavorOf_ == Option::Call ? "Call" : "Put";
            calibrationInfo_->butterflyStyle = butterflyIsBrokerStyle_ ? "Broker" : "Smile";

            std::vector<Real> times, forwards, domDisc, forDisc;
            Date settl = fxConvention_ ? spotDate(*fxConvention_, asof) : spotCalendar_.advance(asof, spotDays_, Days);
            for (auto const& p : expiries) {
                Date d = vol_->optionDateFromTenor(p);
                Date settlFwd = fxConvention_ ? spotDate(*fxConvention_, d) : spotCalendar_.advance(d, spotDays_, Days);
                calibrationInfo_->expiryDates.push_back(d);
                times.push_back(vol_->dayCounter().empty() ? Actual365Fixed().yearFraction(asof, d)
                                                           : vol_->timeFromReference(d));
                domDisc.push_back(domYts_->discount(settlFwd) / domYts_->discount(settl));
                forDisc.push_back(forYts_->discount(settlFwd) / forYts_->discount(settl));
                forwards.push_back(fxSpot_->value() / domDisc.back() * forDisc.back());
            }

            calibrationInfo_->times = times;
            calibrationInfo_->forwards = forwards;

            Date switchExpiry =
                vol_->calendar().empty() ? asof + switchTenor_ : vol_->optionDateFromTenor(switchTenor_);
            Real switchTime = vol_->dayCounter().empty() ? Actual365Fixed().yearFraction(asof, switchExpiry)
                                                         : vol_->timeFromReference(switchExpiry);
            if (switchTenor_ == 0 * Days)
                switchTime = QL_MAX_REAL;

            std::vector<std::vector<Real>> callPricesDelta(times.size(), std::vector<Real>(deltas.size(), 0.0));
            std::vector<std::vector<Real>> callPricesMoneyness(times.size(), std::vector<Real>(moneyness.size(), 0.0));

            calibrationInfo_->isArbitrageFree = true;

            if (reportOnDeltaGrid) {
                calibrationInfo_->deltas = deltas;
                calibrationInfo_->deltaCallPrices =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(deltas.size(), 0.0));
                calibrationInfo_->deltaPutPrices =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(deltas.size(), 0.0));
                calibrationInfo_->deltaGridStrikes =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(deltas.size(), 0.0));
                calibrationInfo_->deltaGridProb =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(deltas.size(), 0.0));
                calibrationInfo_->deltaGridImpliedVolatility =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(deltas.size(), 0.0));
                calibrationInfo_->deltaGridCallSpreadArbitrage =
                    std::vector<std::vector<bool>>(times.size(), std::vector<bool>(deltas.size(), true));
                calibrationInfo_->deltaGridButterflyArbitrage =
                    std::vector<std::vector<bool>>(times.size(), std::vector<bool>(deltas.size(), true));
                DeltaVolQuote::DeltaType dt;
                DeltaVolQuote::AtmType at;
                TLOG("Delta surface arbitrage analysis result (no calendar spread arbitrage included):");
                Real maxTime = QL_MAX_REAL;
                if (!expiries_.empty()) {
                    auto p = QuantLib::ext::dynamic_pointer_cast<ExpiryPeriod>(expiries_.back());
                    maxTime = vol_->timeFromReference(
                        p ? vol_->optionDateFromTenor(p->expiryPeriod())
                          : fxVolPillarDate(*expiries_.back(), asof, vol_->calendar()));
                }
                for (Size i = 0; i < times.size(); ++i) {
                    Real t = times[i];
                    if (t <= switchTime || close_enough(t, switchTime)) {
                        at = atmType_;
                        dt = deltaType_;
                    } else {
                        at = longTermAtmType_;
                        dt = longTermDeltaType_;
                    }
                    // for times after the last quoted expiry we use artificial conventions to avoid problems with
                    // strike from delta conversions: we keep the pa feature, but use fwd delta always and ATM DNS
                    if (t > maxTime) {
                        at = DeltaVolQuote::AtmDeltaNeutral;
                        dt = (deltaType_ == DeltaVolQuote::Spot || deltaType_ == DeltaVolQuote::Fwd)
                                 ? DeltaVolQuote::Fwd
                                 : DeltaVolQuote::PaFwd;
                    }
                    bool validSlice = true;
                    for (Size j = 0; j < deltas.size(); ++j) {
                        DeltaString d(deltas[j]);
                        try {
                            Real strike;
                            if (d.isAtm()) {
                                strike =
                                    QuantExt::getAtmStrike(dt, at, fxSpot_->value(), domDisc[i], forDisc[i], vol_, t);
                            } else if (d.isCall()) {
                                strike = QuantExt::getStrikeFromDelta(Option::Call, d.delta(), dt, fxSpot_->value(),
                                                                      domDisc[i], forDisc[i], vol_, t);
                            } else {
                                strike = QuantExt::getStrikeFromDelta(Option::Put, d.delta(), dt, fxSpot_->value(),
                                                                      domDisc[i], forDisc[i], vol_, t);
                            }
                            Real stddev = std::sqrt(vol_->blackVariance(t, strike));
                            callPricesDelta[i][j] = blackFormula(Option::Call, strike, forwards[i], stddev);
                            
                            if (d.isPut()) {
                                calibrationInfo_->deltaPutPrices[i][j] = blackFormula(Option::Put, strike, forwards[i], stddev, domDisc[i]);
                            } else {
                                calibrationInfo_->deltaCallPrices[i][j] = blackFormula(Option::Call, strike, forwards[i], stddev, domDisc[i]);
                            }
                            
                            calibrationInfo_->deltaGridStrikes[i][j] = strike;
                            calibrationInfo_->deltaGridImpliedVolatility[i][j] = stddev / std::sqrt(t);
                        } catch (const std::exception& e) {
                            validSlice = false;
                            TLOG("error for time " << t << " delta " << deltas[j] << ": " << e.what());
                        }
                    }
                    if (validSlice) {
                        try {
                            QuantExt::CarrMadanMarginalProbability cm(calibrationInfo_->deltaGridStrikes[i],
                                                                      forwards[i], callPricesDelta[i]);
                            calibrationInfo_->deltaGridCallSpreadArbitrage[i] = cm.callSpreadArbitrage();
                            calibrationInfo_->deltaGridButterflyArbitrage[i] = cm.butterflyArbitrage();
                            if (!cm.arbitrageFree())
                                calibrationInfo_->isArbitrageFree = false;
                            calibrationInfo_->deltaGridProb[i] = cm.density();
                            TLOGGERSTREAM(arbitrageAsString(cm));
                        } catch (const std::exception& e) {
                            TLOG("error for time " << t << ": " << e.what());
                            calibrationInfo_->isArbitrageFree = false;
                            TLOGGERSTREAM("..(invalid slice)..");
                        }
                    } else {
                        calibrationInfo_->isArbitrageFree = false;
                        TLOGGERSTREAM("..(invalid slice)..");
                    }
                }
                TLOG("Delta surface arbitrage analysis completed.");
            }

            if (reportOnMoneynessGrid) {
                calibrationInfo_->moneyness = moneyness;
                calibrationInfo_->moneynessCallPrices =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(moneyness.size(), 0.0));
                calibrationInfo_->moneynessPutPrices =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(moneyness.size(), 0.0));
                calibrationInfo_->moneynessGridStrikes =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(moneyness.size(), 0.0));
                calibrationInfo_->moneynessGridProb =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(moneyness.size(), 0.0));
                calibrationInfo_->moneynessGridImpliedVolatility =
                    std::vector<std::vector<Real>>(times.size(), std::vector<Real>(moneyness.size(), 0.0));
                calibrationInfo_->moneynessGridCallSpreadArbitrage =
                    std::vector<std::vector<bool>>(times.size(), std::vector<bool>(moneyness.size(), true));
                calibrationInfo_->moneynessGridButterflyArbitrage =
                    std::vector<std::vector<bool>>(times.size(), std::vector<bool>(moneyness.size(), true));
                calibrationInfo_->moneynessGridCalendarArbitrage =
                    std::vector<std::vector<bool>>(times.size(), std::vector<bool>(moneyness.size(), true));
                for (Size i = 0; i < times.size(); ++i) {
                    Real t = times[i];
                    for (Size j = 0; j < moneyness.size(); ++j) {
                        try {
                            Real strike = moneyness[j] * forwards[i];
                            calibrationInfo_->moneynessGridStrikes[i][j] = strike;
                            Real stddev = std::sqrt(vol_->blackVariance(t, strike));
                            callPricesMoneyness[i][j] = blackFormula(Option::Call, strike, forwards[i], stddev);
                            calibrationInfo_->moneynessGridImpliedVolatility[i][j] = stddev / std::sqrt(t);
                            if (moneyness[j] >= 1) {
                                calibrationInfo_->moneynessCallPrices[i][j] = blackFormula(Option::Call, strike, forwards[i], stddev, domDisc[i]);
                            } else {
                                calibrationInfo_->moneynessPutPrices[i][j] = blackFormula(Option::Put, strike, forwards[i], stddev, domDisc[i]);
                            };
                        } catch (const std::exception& e) {
                            TLOG("error for time " << t << " moneyness " << moneyness[j] << ": " << e.what());
                        }
                    }
                }
                if (!times.empty() && !moneyness.empty()) {
                    try {
                        QuantExt::CarrMadanSurface cm(times, moneyness, fxSpot_->value(), forwards,
                                                      callPricesMoneyness);
                        for (Size i = 0; i < times.size(); ++i) {
                            calibrationInfo_->moneynessGridProb[i] = cm.timeSlices()[i].density();
                        }
                        calibrationInfo_->moneynessGridCallSpreadArbitrage = cm.callSpreadArbitrage();
                        calibrationInfo_->moneynessGridButterflyArbitrage = cm.butterflyArbitrage();
                        calibrationInfo_->moneynessGridCalendarArbitrage = cm.calendarArbitrage();
                        if (!cm.arbitrageFree())
                            calibrationInfo_->isArbitrageFree = false;
                        TLOG("Moneyness surface Arbitrage analysis result:");
                        TLOGGERSTREAM(arbitrageAsString(cm));
                    } catch (const std::exception& e) {
                        TLOG("error: " << e.what());
                        calibrationInfo_->isArbitrageFree = false;
                    }
                    TLOG("Moneyness surface Arbitrage analysis completed:");
                }
            }

            // the bfrr surface provides info on smiles with error, which we report here

            if (reportOnDeltaGrid || reportOnMoneynessGrid) {
                if (auto bfrr = QuantLib::ext::dynamic_pointer_cast<QuantExt::BlackVolatilitySurfaceBFRR>(vol_)) {
                    if (bfrr->deltas().size() != bfrr->currentDeltas().size()) {
                        calibrationInfo_->messages.push_back(
                            "Warning: Used only " + std::to_string(bfrr->currentDeltas().size()) + " deltas of the " +
                            std::to_string(bfrr->deltas().size()) +
                            " deltas that were initially provided, because all smiles were invalid.");
                    }
                    for (Size i = 0; i < bfrr->dates().size(); ++i) {
                        if (bfrr->smileHasError()[i] || bfrr->smileHasWarning()[i]) {
                            calibrationInfo_->messages.push_back(
                                "Smile at expiry " + ore::data::to_string(bfrr->dates()[i]) + " (" +
                                (bfrr->smileHasError()[i] ? "error" : "recoverable warning") +
                                "): " + boost::join(bfrr->smileMessages()[i], " / "));
                        }
                    }
                }
            }

            DLOG("Building calibration info for fx vol surface completed.");
        }

    } catch (std::exception& e) {
        QL_FAIL("fx vol curve building failed: " << e.what());
    } catch (...) {
        QL_FAIL("fx vol curve building failed: unknown error");
    }
}
} // namespace data
} // namespace ore

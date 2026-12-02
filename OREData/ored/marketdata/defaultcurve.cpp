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

#include <ored/utilities/basicparsers.hpp>
#include <ored/utilities/dateparsers.hpp>
#include <ored/utilities/modelparsers.hpp>
#include <ored/marketdata/defaultcurve.hpp>
#include <ored/portfolio/referencedata.hpp>
#include <ored/marketdata/yieldcurve.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/wildcard.hpp>
#include <ored/marketdata/marketdatumparser.hpp>

#include <qle/termstructures/generatordefaulttermstructure.hpp>
#include <qle/termstructures/interpolatedhazardratecurve.hpp>
#include <qle/termstructures/iterativebootstrap.hpp>
#include <qle/termstructures/multisectiondefaultcurve.hpp>
#include <qle/termstructures/probabilitytraits.hpp>
#include <qle/termstructures/terminterpolateddefaultcurve.hpp>
#include <qle/termstructures/survivalprobabilitycurvefromyield.hpp>
#include <qle/utilities/interpolation.hpp>
#include <qle/utilities/time.hpp>

#include <ql/math/interpolations/backwardflatinterpolation.hpp>
#include <ql/math/interpolations/loginterpolation.hpp>
#include <ql/termstructures/credit/defaultprobabilityhelpers.hpp>
#include <ql/termstructures/credit/interpolatedsurvivalprobabilitycurve.hpp>
#include <ql/termstructures/credit/flathazardrate.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <ql/pricingengines/credit/isdacdsengine.hpp>
#include <ql/pricingengines/credit/midpointcdsengine.hpp>
#include <ql/termstructures/yield/flatforward.hpp>
#include <ql/time/schedule.hpp>
// #include <ql/termstructures/yield/bootstraptraits.hpp>
// #include <ql/termstructures/yield/piecewiseyieldcurve.hpp>

#include <algorithm>
#include <set>

using namespace QuantLib;
using namespace std;

namespace {

using namespace ore::data;

struct QuoteData {
    QuoteData() : value(Null<Real>()), runningSpread(Null<Real>()) {}

    QuoteData(const Period& t, Real v, string s, string c, string d, Real rs = Null<Real>())
        : term(t), value(v), seniority(s), ccy(c), docClause(d), runningSpread(rs) {}

    Period term;
    Real value;
    string seniority;
    string ccy;
    string docClause;
    Real runningSpread;
};

bool operator<(const QuoteData& lhs, const QuoteData& rhs) { return lhs.term < rhs.term; }

void addQuote(set<QuoteData>& quotes, const string& configId, const string& name, const Period& tenor, Real value,
              string seniority, string ccy, string docClause, Real runningSpread = Null<Real>()) {

    // Add to quotes, with a check that we have no duplicate tenors
    auto r = quotes.insert(QuoteData(tenor, value, seniority, ccy, docClause, runningSpread));
    QL_REQUIRE(r.second, "duplicate term in quotes found (" << tenor << ") while loading default curve " << configId);
    TLOG("Loaded quote " << name << " for default curve " << configId);
}

set<QuoteData> getRegexQuotes(const Wildcard& wc, const string& configId, DefaultCurveConfig::Config::Type type,
                              const Date& asof, const Loader& loader) {

    using DCCT = DefaultCurveConfig::Config::Type;
    using MDQT = MarketDatum::QuoteType;
    using MDIT = MarketDatum::InstrumentType;
    LOG("Loading regex quotes for default curve " << configId);

    // Loop over the available market data and pick out quotes that match the expression
    set<QuoteData> result;

    std::ostringstream ss1;
    ss1 << MDIT::CDS << "/*";
    Wildcard w1(ss1.str());
    auto data1 = loader.get(w1, asof);

    std::ostringstream ss2;
    ss2 << MDIT::HAZARD_RATE << "/*";
    Wildcard w2(ss2.str());
    auto data2 = loader.get(w2, asof);

    data1.merge(data2);

    for (const auto& md : data1) {

        QL_REQUIRE(md->asofDate() == asof, "MarketDatum asofDate '" << md->asofDate() << "' <> asof '" << asof << "'");

        auto mdit = md->instrumentType();
        auto mdqt = md->quoteType();

        // If we have a CDS spread or hazard rate quote, check it and populate tenor and value if it matches
        if (((type == DCCT::SpreadCDS && mdit == MDIT::CDS)||(type == DCCT::ConvSpreadCDS && mdit == MDIT::CDS)) &&
            (mdqt == MDQT::CREDIT_SPREAD || mdqt == MDQT::CONV_CREDIT_SPREAD)) {

            auto q = QuantLib::ext::dynamic_pointer_cast<CdsQuote>(md);
            QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to CdsQuote");
            if (wc.matches(q->name())) {
                addQuote(result, configId, q->name(), q->term(), q->quote()->value(), q->seniority(), q->ccy(),
                         q->docClause(), q->runningSpread());
            }

        } else if (type == DCCT::Price && (mdit == MDIT::CDS && mdqt == MDQT::PRICE)) {

            auto q = QuantLib::ext::dynamic_pointer_cast<CdsQuote>(md);
            QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to CdsQuote");
            if (wc.matches(q->name())) {
                addQuote(result, configId, q->name(), q->term(), q->quote()->value(), q->seniority(), q->ccy(),
                         q->docClause(), q->runningSpread());
            }

        } else if (type == DCCT::HazardRate && (mdit == MDIT::HAZARD_RATE && mdqt == MDQT::RATE)) {

            auto q = QuantLib::ext::dynamic_pointer_cast<HazardRateQuote>(md);
            QL_REQUIRE(q, "Internal error: could not downcast MarketDatum '" << md->name() << "' to HazardRateQuote");
            if (wc.matches(q->name())) {
                addQuote(result, configId, q->name(), q->term(), q->quote()->value(), q->seniority(), q->ccy(),
                         q->docClause());
            }
        }
    }

    // check whether the set of quotes contains more than one seniority, ccy or doc clause,
    // which probably means that the wildcard has pulled in too many quotes

    std::set<string> seniorities, ccys, docClauses;
    for (auto const& q : result) {
        if (!q.seniority.empty())
            seniorities.insert(q.seniority);
        if (!q.ccy.empty())
            ccys.insert(q.ccy);
        if (!q.docClause.empty())
            docClauses.insert(q.docClause);
    }

    QL_REQUIRE(seniorities.size() < 2, "More than one seniority found in wildcard quotes.");
    QL_REQUIRE(ccys.size() < 2, "More than one seniority found in wildcard quotes.");
    QL_REQUIRE(docClauses.size() < 2, "More than one seniority found in wildcard quotes.");

    // We don't check for an empty set of CDS quotes here. We check it later because under some circumstances,
    // it may be allowable to have no quotes.
    if (type != DCCT::SpreadCDS && type != DCCT::Price) {
        QL_REQUIRE(!result.empty(), "No market points found for curve config " << configId);
    }

    LOG("DefaultCurve " << configId << " loaded and using " << result.size() << " quotes.");

    return result;
}

set<QuoteData> getExplicitQuotes(const vector<pair<string, bool>>& quotes, const string& configId,
                                 DefaultCurveConfig::Config::Type type, const Date& asof, const Loader& loader) {

    using DCCT = DefaultCurveConfig::Config::Type;
    LOG("Loading explicit quotes for default curve " << configId);

    set<QuoteData> result;
    for (const auto& p : quotes) {
        if (QuantLib::ext::shared_ptr<MarketDatum> md = loader.get(p, asof)) {
            if (type == DCCT::SpreadCDS || type == DCCT::Price) {
                auto q = QuantLib::ext::dynamic_pointer_cast<CdsQuote>(md);
                QL_REQUIRE(q, "Quote " << p.first << " for config " << configId << " should be a CdsQuote");
                QL_REQUIRE(q->quoteType() != MarketDatum::QuoteType::CONV_CREDIT_SPREAD,
                           "Conventional credit spread are currently not supported for default curves");
                addQuote(result, configId, q->name(), q->term(), q->quote()->value(), q->seniority(), q->ccy(),
                         q->docClause(), q->runningSpread());
            } else {
                auto q = QuantLib::ext::dynamic_pointer_cast<HazardRateQuote>(md);
                QL_REQUIRE(q, "Quote " << p.first << " for config " << configId << " should be a HazardRateQuote");
                addQuote(result, configId, q->name(), q->term(), q->quote()->value(), q->seniority(), q->ccy(),
                         q->docClause());
            }
        }
    }

    // We don't check for an empty set of CDS quotes here. We check it later because under some circumstances,
    // it may be allowable to have no quotes.
    if (type != DCCT::SpreadCDS && type != DCCT::Price) {
        QL_REQUIRE(!result.empty(), "No market points found for curve config " << configId);
    }

    LOG("DefaultCurve " << configId << " using " << result.size() << " default quotes of " << quotes.size()
                        << " requested quotes.");

    return result;
}

set<QuoteData> getConfiguredQuotes(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                   const Date& asof, const Loader& loader) {

    using DCCT = DefaultCurveConfig::Config::Type;
    auto type = config.type();
    QL_REQUIRE(type == DCCT::SpreadCDS || type == DCCT::Price || type == DCCT::HazardRate || type == DCCT::ConvSpreadCDS,
               "getConfiguredQuotes expects a curve type of SpreadCDS, Price or HazardRate.");
    QL_REQUIRE(!config.cdsQuotes().empty(), "No quotes configured for curve " << curveID);

    // We may have a _single_ regex quote or a list of explicit quotes. Check if we have single regex quote.
    std::vector<std::string> tmp;
    std::transform(config.cdsQuotes().begin(), config.cdsQuotes().end(), std::back_inserter(tmp),
                   [](const std::pair<std::string, bool>& p) { return p.first; });
    auto wildcard = getUniqueWildcard(tmp);

    if (wildcard) {
        return getRegexQuotes(*wildcard, curveID, config.type(), asof, loader);
    } else {
        return getExplicitQuotes(config.cdsQuotes(), curveID, config.type(), asof, loader);
    }
}

} // namespace

namespace ore {
namespace data {

DefaultCurve::DefaultCurve(Date asof, DefaultCurveSpec spec, const Loader& loader,
                           const CurveConfigurations& curveConfigs,
                           map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves,
                           map<string, QuantLib::ext::shared_ptr<DefaultCurve>>& defaultCurves,
                           QuantLib::ext::shared_ptr<ReferenceDataManager> referenceData,
                           const bool buildCalibrationInfo) {
                           
    const QuantLib::ext::shared_ptr<DefaultCurveConfig>& configs = curveConfigs.defaultCurveConfig(spec.curveConfigID());
    bool built = false;
    std::string errors;
    std::string typeStr;
    // Try building the curve with each config in turn, until one works
    // run first all configs with implyDefaultFromMarket false, only if all configurations have failed
    // we retry CDSSpread and Price configurations that have implyDefaultFromMarket true
    std::set<size_t> configsWithImplyDefaultFromMarket;
    for (auto const& implyDefaultFromMarket : {false, true}) {
        for (auto const& config : configs->configs()) {
            if (implyDefaultFromMarket && ((config.second.type() != DefaultCurveConfig::Config::Type::SpreadCDS &&
                                            config.second.type() != DefaultCurveConfig::Config::Type::Price) ||
                                           !config.second.implyDefaultFromMarket().value_or(false))) {
                // For the second pass we only want SpreadCDS/Price configs that have
                // implyDefaultFromMarket set to true
                continue;
            }
            try {
                recoveryRate_ = Null<Real>();
                if (!config.second.recoveryRateQuote().empty()) {
                    // handle case where the recovery rate is hardcoded in the curve config
                    if (!tryParseReal(config.second.recoveryRateQuote(), recoveryRate_)) {
                        Wildcard wc(config.second.recoveryRateQuote());
                        if (wc.hasWildcard()) {
                            for (auto const& q : loader.get(wc, asof)) {
                                if (wc.matches(q->name())) {
                                    QL_REQUIRE(recoveryRate_ == Null<Real>() ||
                                                   QuantLib::close_enough(recoveryRate_, q->quote()->value()),
                                               "There is more than one recovery rate with different values matching "
                                               "the pattern '"
                                                   << wc.pattern() << "', values: " << recoveryRate_ << ", "
                                                   << q->quote()->value());
                                    recoveryRate_ = q->quote()->value();
                                }
                            }
                        } else {
                            QL_REQUIRE(loader.has(config.second.recoveryRateQuote(), asof),
                                       "There is no market data for the requested recovery rate "
                                           << config.second.recoveryRateQuote());
                            recoveryRate_ = loader.get(config.second.recoveryRateQuote(), asof)->quote()->value();
                        }
                    }
                }

                // Build the default curve of the requested type
                switch (config.second.type()) {
                case DefaultCurveConfig::Config::Type::SpreadCDS:
                case DefaultCurveConfig::Config::Type::ConvSpreadCDS:
                case DefaultCurveConfig::Config::Type::Price:
                    buildCdsCurve(configs->curveID(), config.second, asof, spec, loader, yieldCurves,
                                  implyDefaultFromMarket, referenceData);
                    typeStr = "SpreadCDS";
                    break;
                case DefaultCurveConfig::Config::Type::HazardRate:
                    buildHazardRateCurve(configs->curveID(), config.second, asof, spec, loader);
                    typeStr = "HazardRate";
                    break;
                case DefaultCurveConfig::Config::Type::Benchmark:
                    buildBenchmarkCurve(configs->curveID(), config.second, asof, spec, loader, yieldCurves);
                    typeStr = "Benchmark";
                    break;
                case DefaultCurveConfig::Config::Type::MultiSection:
                    buildMultiSectionCurve(configs->curveID(), config.second, asof, spec, loader, defaultCurves);
                    typeStr = "MultiSection";
                    break;
                case DefaultCurveConfig::Config::Type::TransitionMatrix:
                    buildTransitionMatrixCurve(configs->curveID(), config.second, asof, spec, loader, defaultCurves);
                    typeStr = "TransitionMatrix";
                    break;
                case DefaultCurveConfig::Config::Type::Null:
                    buildNullCurve(configs->curveID(), config.second, asof, spec);
                    typeStr = "Null";
                    break;
                case DefaultCurveConfig::Config::Type::YieldCurve:
                    buildYieldCurveAsDefaultCurve(configs->curveID(), config.second, asof, spec, yieldCurves);
                    break;
                default:
                    QL_FAIL("The DefaultCurveConfig type " << static_cast<int>(config.second.type())
                                                           << " was not recognised");
                }
                built = true;

                if (buildCalibrationInfo) {
                    auto calInfo = QuantLib::ext::make_shared<DefaultCurveCalibrationInfo>();

                    // Get Report Config details first
                    try {
                        ReportConfig rc =
                            effectiveReportConfig(curveConfigs.reportConfigDefaultCurves(), configs->reportConfig());
                        std::vector<QuantLib::Period> pillars = *rc.expiries();
                        if (!pillars.empty()) {
                            calInfo->pillarDates.clear();
                            for (auto const& p : pillars)
                                calInfo->pillarDates.push_back(asof + p);
                        }
                    } catch (...) {
                        DLOG(
                            "Report configuration for default curves not set - using predefined/default pillar dates.");
                    }

                    // Build calibration structure
                    calInfo->typeStr = typeStr;
                    calInfo->dayCounter = config.second.dayCounter().name();
                    calInfo->calendar = curve_->refData().calendar.name();
                    calInfo->runningSpread = config.second.runningSpread();

                    if (calInfo->pillarDates.empty()) {
                        for (auto const& p : DefaultCurveCalibrationInfo::defaultPeriods)
                            calInfo->pillarDates.push_back(asof + p);
                    }
                    for (auto const& d : calInfo->pillarDates) {
                        calInfo->defaultProb.push_back(curve_->curve()->defaultProbability(d, true));
                        calInfo->survivalProb.push_back(curve_->curve()->survivalProbability(d, true));
                        calInfo->hazardRates.push_back(curve_->curve()->hazardRate(d, true));
                        calInfo->defaultDensities.push_back(curve_->curve()->defaultDensity(d, true));
                    }

                    calibrationInfo_ = calInfo;
                }

                break;
            } catch (exception& e) {
                std::ostringstream message;
                message << "build attempt failed for " << configs->curveID() << " using config with priority "
                        << config.first << ": " << e.what();
                DLOG(message.str());
                if (!errors.empty())
                    errors += ", ";
                errors += message.str();
            }
        }
        if (built)
            break;
    }
    QL_REQUIRE(built, "default curve building failed for " << spec.curveConfigID() << ": " << errors);
}

void DefaultCurve::buildCdsCurve(const std::string& curveID, const DefaultCurveConfig::Config& config, const Date& asof,
                                 const DefaultCurveSpec& spec, const Loader& loader,
                                 map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves,
                                 bool implyDefaultFromMarket,
                                 QuantLib::ext::shared_ptr<ReferenceDataManager> referenceData) {

    LOG("Start building default curve of type SpreadCDS for curve " << curveID << " and  implyDefaultFromMarket = "
        << to_string(implyDefaultFromMarket));

    QL_REQUIRE(config.type() == DefaultCurveConfig::Config::Type::SpreadCDS ||
               config.type() == DefaultCurveConfig::Config::Type::Price ||
               config.type() == DefaultCurveConfig::Config::Type::ConvSpreadCDS,
               "DefaultCurve::buildCdsCurve expected a default curve configuration with type SpreadCDS/Price");
    QL_REQUIRE(recoveryRate_ != Null<Real>(), "DefaultCurve: recovery rate needed to build SpreadCDS curve");

    // Get the CDS curve conventions
    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();
    QL_REQUIRE(conventions->has(config.conventionID()), "No conventions found with id " << config.conventionID());
    QuantLib::ext::shared_ptr<CdsConvention> cdsConv =
        QuantLib::ext::dynamic_pointer_cast<CdsConvention>(conventions->get(config.conventionID()));
    QL_REQUIRE(cdsConv, "SpreadCDS curves require CDS convention");

    // Get the discount curve for use in the CDS spread curve bootstrap
    auto it = yieldCurves.find(config.discountCurveID());
    QL_REQUIRE(it != yieldCurves.end(), "The discount curve, " << config.discountCurveID()
                                                               << ", required in the building of the curve, "
                                                               << spec.name() << ", was not found.");
    Handle<YieldTermStructure> discountCurve = it->second->handle(config.discountCurveID());

    // Get the CDS spread / price curve quotes
    set<QuoteData> quotes = getConfiguredQuotes(curveID, config, asof, loader);

    // Set up ref data for the curve, except runningSpread which is set below
    QuantExt::CreditCurve::RefData refData = createRefData(config.indexTerm(), config.startDate(), cdsConv);

    // If the configuration instructs us to imply a default from the market data, we do it here.
    if (implyDefaultFromMarket) {
        if (recoveryRate_ != Null<Real>() && quotes.empty()) {
            // Assume entity is in default, between event determination date and auction date. Build a survival
            // probability curve with value 0.0 tomorrow to approximate this and allow dependent instruments to price.
            // Need to use small but positive numbers to avoid downstream issues with log linear survivals e.g. below
            // and in places like ScenarioSimMarket.
            vector<Date> dates{asof, asof + 1 * Years, asof + 10 * Years};
            vector<Real> survivalProbs{1.0, 1e-16, 1e-18};
            curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
                Handle<DefaultProbabilityTermStructure>(
                    QuantLib::ext::make_shared<QuantExt::InterpolatedSurvivalProbabilityCurve<LogLinear>>(
                        dates, survivalProbs, config.dayCounter(), Calendar(), std::vector<Handle<Quote>>(),
                        std::vector<Date>(), LogLinear())),
                discountCurve, Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(recoveryRate_)), refData);
            curve_->curve()->enableExtrapolation();
            WLOG("DefaultCurve: recovery rate found but no CDS quotes for "
                 << curveID << " and "
                 << "ImplyDefaultFromMarket is true. Curve built that gives default immediately.");
            return;
        }
    } else {
        QL_REQUIRE(!quotes.empty(), "No market points found for CDS curve config " << curveID);
    }

    // Create the CDS instrument helpers, only keep alive helpers
    vector<QuantLib::ext::shared_ptr<QuantExt::DefaultProbabilityHelper>> helpers;
    std::map<QuantLib::Date, QuantLib::Period> helperQuoteTerms;
    Real runningSpread = Null<Real>();
    QuantExt::CreditDefaultSwap::ProtectionPaymentTime ppt = cdsConv->paysAtDefaultTime()
                                                                 ? QuantExt::CreditDefaultSwap::atDefault
                                                                 : QuantExt::CreditDefaultSwap::atPeriodEnd;

    if (config.type() == DefaultCurveConfig::Config::Type::SpreadCDS) {
        refData.type = "SpreadCDS";
        for (auto quote : quotes) {
            try {
                if ((cdsConv->rule() == DateGeneration::CDS || cdsConv->rule() == DateGeneration::CDS2015 ||
                     cdsConv->rule() == DateGeneration::OldCDS) &&
                    cdsMaturity(asof, quote.term, cdsConv->rule()) <= asof + 1 * Days) {
                    auto maturity = cdsMaturity(asof, quote.term, cdsConv->rule());
                    WLOG("DefaultCurve:: SKIP cds with term "
                         << quote.term << " because cds maturity (" << io::iso_date(maturity)
                         << ") is <= T + 1 (T =" << io::iso_date(asof)
                         << "), but by standard conventioons the first CDS payment is the next IMM payment"
                            "date strictly after T + 1.");
                    continue;
                };
                helpers.push_back(QuantLib::ext::make_shared<SpreadCdsHelper>(
                                      quote.value, quote.term, cdsConv->settlementDays(), cdsConv->calendar(),
                                      cdsConv->frequency(), cdsConv->paymentConvention(), cdsConv->rule(),
                                      cdsConv->dayCounter(), recoveryRate_, discountCurve,
                                      CreditDefaultSwap::PricingModel::Midpoint, cdsConv->settlesAccrual(), ppt,
                                      config.startDate(), cdsConv->lastPeriodDayCounter()));
                runningSpread = config.runningSpread();
                helperQuoteTerms[helpers.back()->latestDate()] = quote.term;
            } catch (exception& e) {
                if (quote.term == Period(0, Months)) {
                    WLOG("DefaultCurve:: Cannot add quote of term 0M to CDS curve " << curveID << " for asof date "
                                                                                    << asof);
                } else {
                    QL_FAIL("DefaultCurve:: Failed to add quote of term " << quote.term << " to CDS curve " << curveID
                                                                          << " for asof date " << asof
                                                                          << ", with error: " << e.what());
                }
            }
        }
    }else if(config.type() == DefaultCurveConfig::Config::Type::ConvSpreadCDS){
        refData.type = "ConvSpreadCDS";
        for (auto quote : quotes) {
            try {
                if ((cdsConv->rule() == DateGeneration::CDS || cdsConv->rule() == DateGeneration::CDS2015 ||
                     cdsConv->rule() == DateGeneration::OldCDS) &&
                    cdsMaturity(asof, quote.term, cdsConv->rule()) <= asof + 1 * Days) {
                    auto maturity = cdsMaturity(asof, quote.term, cdsConv->rule());
                    
                    WLOG("DefaultCurve:: SKIP cds with term "
                         << quote.term << " because cds maturity (" << io::iso_date(maturity)
                         << ") is <= T + 1 (T =" << io::iso_date(asof)
                         << "), but by standard conventioons the first CDS payment is the next IMM payment"
                            "date strictly after T + 1.");
                    continue;
                };
                Real notional = 1000000;
                auto convSpread = quote.value;
                // Use configured/convention start date and calendar
                Date maturity = cdsMaturity(asof, quote.term, cdsConv->rule());
                Schedule schedule(asof, maturity, Period(cdsConv->frequency()), cdsConv->calendar(),  cdsConv->paymentConvention(), 
                                 cdsConv->paymentConvention(), cdsConv->rule(), false);
                
                // CDS quoted at conventional/quoted spread
                // Solve for flat hazard with quoted spread
                ext::shared_ptr<CreditDefaultSwap> cdsConvSpread = ext::make_shared<CreditDefaultSwap>(
                    Protection::Buyer, notional, convSpread, schedule, cdsConv->paymentConvention(), Actual360(),
                    cdsConv->settlesAccrual(), QuantLib::CreditDefaultSwap::atDefault,
                    Date(), QuantLib::ext::shared_ptr<Claim>());

                ext::shared_ptr<SimpleQuote> flatRate = ext::make_shared<SimpleQuote>(0.0);
                Handle<DefaultProbabilityTermStructure> dProbTS(
                    ext::shared_ptr<DefaultProbabilityTermStructure>(
                        new FlatHazardRate(0, NullCalendar(), Handle<Quote>(flatRate), Actual365Fixed())
                    )
                );
                auto dummyYTS = Handle<YieldTermStructure>(ext::make_shared<FlatForward>(0, NullCalendar(), 0.0, Actual365Fixed()));
                ext::shared_ptr<PricingEngine> engineInit( new IsdaCdsEngine(dProbTS, 0.4, dummyYTS));
                cdsConvSpread->setPricingEngine(engineInit);

                // Flat hazard implied by conventional spread (ISDA model)
                Real h = cdsConvSpread->impliedHazardRate(0.0, discountCurve, Actual365Fixed(), recoveryRate_, 1e-12,
                                                          CreditDefaultSwap::ISDA);

                // Price the fixed-coupon CDS with h and real recovery rate to get upfront
                Handle<DefaultProbabilityTermStructure> dProb(
                    ext::shared_ptr<DefaultProbabilityTermStructure>(
                        new FlatHazardRate(0, cdsConv->calendar(), h, Actual365Fixed())
                    )
                );

                QL_REQUIRE(config.runningSpread() != Null<Real>(), "RunningSpread required with ConvSpread.");
                Rate fixedCoupon = config.runningSpread();

                // Fixed-coupon CDS; ask for fairUpfront
                Date upfrontSettle = cdsConv->calendar().advance(asof, cdsConv->upfrontSettlementDays() * Days);
                ext::shared_ptr<CreditDefaultSwap> fixedCpnTrade = ext::make_shared<CreditDefaultSwap>(
                    Protection::Buyer, notional, 0.0, fixedCoupon, schedule, cdsConv->paymentConvention(),
                    Actual360(), cdsConv->settlesAccrual(), QuantLib::CreditDefaultSwap::atDefault,
                    asof, upfrontSettle);

                ext::shared_ptr<PricingEngine> engine(new IsdaCdsEngine(dProb, recoveryRate_, discountCurve));
                fixedCpnTrade->setPricingEngine(engine);

                // Real fairSpreadClean = fixedCpnTrade->fairSpreadClean();
                Rate calcUpfront = fixedCpnTrade->fairUpfront();

                auto tmp = QuantLib::ext::make_shared<UpfrontCdsHelper>(
                    calcUpfront, fixedCoupon, quote.term, cdsConv->settlementDays(), cdsConv->calendar(),
                    cdsConv->frequency(), cdsConv->paymentConvention(), cdsConv->rule(), cdsConv->dayCounter(),
                    recoveryRate_, discountCurve, CreditDefaultSwap::PricingModel::Midpoint, cdsConv->upfrontSettlementDays(), cdsConv->settlesAccrual(), ppt,
                    config.startDate(), cdsConv->lastPeriodDayCounter());
            
                if (tmp->latestDate() > asof) {
                    helpers.push_back(tmp);
                }
                helperQuoteTerms[tmp->latestDate()] = quote.term;
            } catch (exception& e) {
                if (quote.term == Period(0, Months)) {
                    WLOG("DefaultCurve:: Cannot add quote of term 0M to CDS curve " << curveID << " for asof date "
                                                                                    << asof);
                } else {
                    QL_FAIL("DefaultCurve:: Failed to add quote of term " << quote.term << " to CDS curve " << curveID
                                                                          << " for asof date " << asof
                                                                          << ", with error: " << e.what());
                }
            }
        }
    }else {
        bool priceIsUpfront = config.priceIsUpfront().value_or(true);
        refData.type = priceIsUpfront ? "Upfront" : "Price";

        for (auto quote : quotes) {
            // If there is no running spread encoded in the quote, the config must have one.
            runningSpread = quote.runningSpread;
            if (runningSpread == Null<Real>() && !cdsConv->usesReferenceData()) {
                QL_REQUIRE(config.runningSpread() != Null<Real>(),
                           "A running spread was not provided in the quote "
                               << "string so it must be provided in the config for CDS upfront curve " << curveID);
                runningSpread = config.runningSpread();
            }
            QuantLib::ext::shared_ptr<UpfrontCdsHelper> helper;
            Real quoteValue = priceIsUpfront ? quote.value : 1 - quote.value;
            if (cdsConv->usesReferenceData()) {
                QuantLib::ext::shared_ptr<BondReferenceDatum> refDatum = QuantLib::ext::dynamic_pointer_cast<BondReferenceDatum>(
                    referenceData->getData(BondReferenceDatum::TYPE, curveID));
                
                auto legData = refDatum->bondData().legData.front();
                if(runningSpread == Null<Real>()) {
                    QuantLib::ext::shared_ptr<FixedLegData> fixedLegData = QuantLib::ext::dynamic_pointer_cast<FixedLegData>(refDatum->bondData().legData.front().concreteLegData());
                    QL_REQUIRE(fixedLegData->rates().size() > 0,
                                "A running spread was not provided in the quote string, the config for the CDS upfront curve " << curveID 
                                << " or the reference datum " <<refDatum->id());
                    
                    runningSpread = fixedLegData->rates().back();
                }
                ScheduleData scheduleData = legData.schedule();
                QuantLib::Schedule schedule = makeSchedule(scheduleData);
                auto dc = parseDayCounter(legData.dayCounter());
                helper = QuantLib::ext::make_shared<UpfrontCdsHelper>(
                    quoteValue, runningSpread, schedule, dc, recoveryRate_, discountCurve,
                    CreditDefaultSwap::PricingModel::Midpoint, cdsConv->upfrontSettlementDays(),
                    cdsConv->settlesAccrual(), ppt, dc, true);
            } else {
                helper = QuantLib::ext::make_shared<UpfrontCdsHelper>(
                    quoteValue, runningSpread, quote.term, cdsConv->settlementDays(), cdsConv->calendar(),
                    cdsConv->frequency(), cdsConv->paymentConvention(), cdsConv->rule(), cdsConv->dayCounter(),
                    recoveryRate_, discountCurve, CreditDefaultSwap::PricingModel::Midpoint,
                    cdsConv->upfrontSettlementDays(), cdsConv->settlesAccrual(), ppt, config.startDate(),
                    cdsConv->lastPeriodDayCounter());
            }
            if (helper->latestDate() > asof) {
                helpers.push_back(helper);
            }
            helperQuoteTerms[helper->latestDate()] = quote.term;
        }
    }

    QL_REQUIRE(!helpers.empty(), "DefaultCurve: no alive quotes found.");

    refData.runningSpread = runningSpread;

    // Ensure that the helpers are sorted. This is done in IterativeBootstrap, but we need
    // a sorted instruments vector in the code here as well.
    std::sort(helpers.begin(), helpers.end(), QuantLib::detail::BootstrapHelperSorter());

    // Get configuration values for bootstrap
    Real accuracy = config.bootstrapConfig().accuracy();
    Real globalAccuracy = config.bootstrapConfig().globalAccuracy();
    bool dontThrow = config.bootstrapConfig().dontThrow();
    Size maxAttempts = config.bootstrapConfig().maxAttempts();
    Real maxFactor = config.allowNegativeRates() ? config.bootstrapConfig().maxFactor() : 1.0;
    Real minFactor = config.bootstrapConfig().minFactor();
    Size dontThrowSteps = config.bootstrapConfig().dontThrowSteps();

    typedef PiecewiseDefaultCurve<QuantExt::SurvivalProbability, LogLinear, QuantExt::IterativeBootstrap> SpCurve;
    SpCurve::bootstrap_type btconfig(accuracy, globalAccuracy, dontThrow, maxAttempts, maxFactor,
                                                   minFactor, dontThrowSteps);
    QuantLib::ext::shared_ptr<DefaultProbabilityTermStructure> qlCurve;

    if (config.indexTerm() != 0 * Days) {

        // build flat index curve picking a quote with identical term as configured if possible
        // otherwise build interpolated curve using the existing quotes

        std::vector<Real> helperTermTimes;
        for (auto const& h : helpers) {
            helperTermTimes.push_back(QuantExt::periodToTime(helperQuoteTerms[h->latestDate()]));
        }

        Real t = QuantExt::periodToTime(config.indexTerm());
        Size helperIndex_m, helperIndex_p;
        Real alpha;
        std::tie(helperIndex_m, helperIndex_p, alpha) = QuantExt::interpolationIndices(helperTermTimes, t);

        auto tmp1 = QuantLib::ext::make_shared<SpCurve>(
            asof, std::vector<QuantLib::ext::shared_ptr<QuantExt::DefaultProbabilityHelper>>{helpers[helperIndex_m]},
            config.dayCounter(), LogLinear(), btconfig);
        Date d1 = helpers[helperIndex_m]->pillarDate();
        Real p1 = tmp1->survivalProbability(d1);
        auto tmp1i = QuantLib::ext::make_shared<QuantExt::InterpolatedSurvivalProbabilityCurve<LogLinear>>(
            std::vector<Date>{asof, d1}, std::vector<Real>{1.0, p1}, config.dayCounter(), Calendar(),
            std::vector<Handle<Quote>>(), std::vector<Date>(), LogLinear(), config.allowNegativeRates());

        if (close_enough(alpha, 1.0)) {
            qlCurve = tmp1i;
        } else {
            auto tmp2 = QuantLib::ext::make_shared<SpCurve>(
                asof, std::vector<QuantLib::ext::shared_ptr<QuantExt::DefaultProbabilityHelper>>{helpers[helperIndex_p]},
                config.dayCounter(), LogLinear(), btconfig);
            Date d2 = helpers[helperIndex_p]->pillarDate();
            Real p2 = tmp2->survivalProbability(d2);
            auto tmp2i = QuantLib::ext::make_shared<QuantExt::InterpolatedSurvivalProbabilityCurve<LogLinear>>(
                std::vector<Date>{asof, d2}, std::vector<Real>{1.0, p2}, config.dayCounter(), Calendar(),
                std::vector<Handle<Quote>>(), std::vector<Date>(), LogLinear(), config.allowNegativeRates());
            tmp1i->enableExtrapolation();
            tmp2i->enableExtrapolation();
            qlCurve = QuantLib::ext::make_shared<QuantExt::TermInterpolatedDefaultCurve>(
                Handle<DefaultProbabilityTermStructure>(tmp1i), Handle<DefaultProbabilityTermStructure>(tmp2i), alpha);
        }

    } else {

        // build single name curve

        QuantLib::ext::shared_ptr<DefaultProbabilityTermStructure> tmp = QuantLib::ext::make_shared<SpCurve>(
            asof, helpers, config.dayCounter(), LogLinear(),
            QuantExt::IterativeBootstrap<SpCurve>(accuracy, globalAccuracy, dontThrow, maxAttempts, maxFactor,
                                                  minFactor, dontThrowSteps));

        // As for yield curves we need to copy the piecewise curve because on eval date changes the relative date
        // helpers with trigger a bootstrap.
        vector<Date> dates;
        vector<Real> survivalProbs;
        dates.push_back(asof);
        survivalProbs.push_back(1.0);

        for (Size i = 0; i < helpers.size(); ++i) {
            if (helpers[i]->latestDate() > asof) {
                Date pillarDate = helpers[i]->pillarDate();
                Probability sp = tmp->survivalProbability(pillarDate);

                // In some cases the bootstrapped survival probability at one tenor will be `close` to that at a
                // previous tenor. Here we don't add that survival probability and date to avoid issues when creating
                // the InterpolatedSurvivalProbabilityCurve below.
                if (!survivalProbs.empty() && close(survivalProbs.back(), sp)) {
                    DLOG("Survival probability for curve " << spec.name() << " at date " << io::iso_date(pillarDate)
                                                           << " is the same as that at previous date "
                                                           << io::iso_date(dates.back()) << " so skipping it.");
                    continue;
                }

                dates.push_back(pillarDate);
                survivalProbs.push_back(sp);
                TLOG(io::iso_date(pillarDate) << "," << fixed << setprecision(9) << sp);
            }
        }
        if (dates.size() == 1) {
            // We might have removed points above. To make the interpolation work, we need at least two points though.
            dates.push_back(dates.back() + 1);
            survivalProbs.push_back(survivalProbs.back());
        }
        qlCurve = QuantLib::ext::make_shared<QuantExt::InterpolatedSurvivalProbabilityCurve<LogLinear>>(
            dates, survivalProbs, config.dayCounter(), Calendar(), std::vector<Handle<Quote>>(), std::vector<Date>(),
            LogLinear(), config.allowNegativeRates());
    }

    if (config.extrapolation()) {
        qlCurve->enableExtrapolation();
        DLOG("DefaultCurve: Enabled Extrapolation");
    }

    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(Handle<DefaultProbabilityTermStructure>(qlCurve), discountCurve,
                                                       Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(recoveryRate_)),
                                                       refData);

    LOG("Finished building default curve of type SpreadCDS for curve " << curveID);
}

void DefaultCurve::buildHazardRateCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                        const Date& asof, const DefaultCurveSpec& spec, const Loader& loader) {

    LOG("Start building default curve of type HazardRate for curve " << curveID);

    QL_REQUIRE(config.type() == DefaultCurveConfig::Config::Type::HazardRate,
               "DefaultCurve::buildHazardRateCurve expected a default curve configuration with type HazardRate");

    // Get the hazard rate curve conventions
    QuantLib::ext::shared_ptr<Conventions> conventions = InstrumentConventions::instance().conventions();
    QL_REQUIRE(conventions->has(config.conventionID()), "No conventions found with id " << config.conventionID());
    QuantLib::ext::shared_ptr<CdsConvention> cdsConv =
        QuantLib::ext::dynamic_pointer_cast<CdsConvention>(conventions->get(config.conventionID()));
    QL_REQUIRE(cdsConv, "HazardRate curves require CDS convention");

    // Get the hazard rate quotes
    set<QuoteData> quotes = getConfiguredQuotes(curveID, config, asof, loader);

    // Build the hazard rate curve
    Calendar cal = cdsConv->calendar();
    vector<Date> dates;
    vector<Real> quoteValues;

    // If first term is not zero, add asof point
    if (quotes.begin()->term != 0 * Days) {
        LOG("DefaultCurve: add asof (" << asof << "), hazard rate " << quotes.begin()->value << ", as not given");
        dates.push_back(asof);
        quoteValues.push_back(quotes.begin()->value);
    }

    for (auto quote : quotes) {
        
        dates.push_back(cal.advance(asof, quote.term, Following, false));
        quoteValues.push_back(quote.value);
    }

    LOG("DefaultCurve: set up interpolated hazard rate curve");
    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
        Handle<DefaultProbabilityTermStructure>(QuantLib::ext::make_shared<QuantExt::InterpolatedHazardRateCurve<BackwardFlat>>(
            dates, quoteValues, config.dayCounter(), BackwardFlat(), config.allowNegativeRates())));

    if (config.extrapolation()) {
        curve_->curve()->enableExtrapolation();
        DLOG("DefaultCurve: Enabled Extrapolation");
    }

    if (recoveryRate_ == Null<Real>()) {
        LOG("DefaultCurve: setting recovery rate to 0.0 for hazard rate curve, because none is given.");
        recoveryRate_ = 0.0;
    }

    // Force bootstrap so that errors are thrown during the build, not later
    curve_->curve()->survivalProbability(QL_EPSILON);

    LOG("Finished building default curve of type HazardRate for curve " << curveID);
}

void DefaultCurve::buildBenchmarkCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                       const Date& asof, const DefaultCurveSpec& spec, const Loader& loader,
                                       map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {

    LOG("Start building default curve of type Benchmark for curve " << curveID);

    QL_REQUIRE(config.type() == DefaultCurveConfig::Config::Type::Benchmark,
               "DefaultCurve::buildBenchmarkCurve expected a default curve configuration with type Benchmark");

    if (recoveryRate_ == Null<Real>())
        recoveryRate_ = 0.0;

    // Populate benchmark yield curve
    auto it = yieldCurves.find(config.benchmarkCurveID());
    QL_REQUIRE(it != yieldCurves.end(), "The benchmark curve, " << config.benchmarkCurveID()
                                                                << ", required in the building of the curve, "
                                                                << spec.name() << ", was not found.");
    QuantLib::ext::shared_ptr<YieldCurve> benchmarkCurve = it->second;

    // Populate source yield curve
    it = yieldCurves.find(config.sourceCurveID());
    QL_REQUIRE(it != yieldCurves.end(), "The source curve, " << config.sourceCurveID()
                                                             << ", required in the building of the curve, "
                                                             << spec.name() << ", was not found.");
    QuantLib::ext::shared_ptr<YieldCurve> sourceCurve = it->second;

    // Parameters from the configuration
    vector<Period> pillars = parseVectorOfValues<Period>(config.pillars(), &parsePeriod);
    Calendar cal = config.calendar();
    Size spotLag = config.spotLag();

    // Create the implied survival curve
    vector<Date> dates;
    vector<Real> impliedSurvProb;
    Date spot = cal.advance(asof, spotLag * Days);
    for (Size i = 0; i < pillars.size(); ++i) {
        dates.push_back(cal.advance(spot, pillars[i]));
        Real tmp = dates[i] == asof ? 1.0
                                    : sourceCurve->handle(config.sourceCurveID())->discount(dates[i]) /
                                          benchmarkCurve->handle(config.benchmarkCurveID())->discount(dates[i]);
        // if a non-zero recovery rate is given, we adjust the implied surv probability according to a market value
        // recovery model (see the documentation of the benchmark curve in the user guide for more details)
        impliedSurvProb.push_back(std::pow(tmp, 1.0 / (1.0 - recoveryRate_)));
    }
    QL_REQUIRE(dates.size() > 0, "DefaultCurve (Benchmark): no dates given");

    // Insert SP = 1.0 at asof if asof date is not in the pillars
    if (dates[0] != asof) {
        dates.insert(dates.begin(), asof);
        impliedSurvProb.insert(impliedSurvProb.begin(), 1.0);
    }

    LOG("DefaultCurve: set up interpolated surv prob curve as yield over benchmark");
    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(Handle<DefaultProbabilityTermStructure>(
        QuantLib::ext::make_shared<QuantExt::InterpolatedSurvivalProbabilityCurve<LogLinear>>(
            dates, impliedSurvProb, config.dayCounter(), Calendar(), std::vector<Handle<Quote>>(), std::vector<Date>(),
            LogLinear(), config.allowNegativeRates())));

    if (config.extrapolation()) {
        curve_->curve()->enableExtrapolation();
        DLOG("DefaultCurve: Enabled Extrapolation");
    }

    // Force bootstrap so that errors are thrown during the build, not later
    curve_->curve()->survivalProbability(QL_EPSILON);

    LOG("Finished building default curve of type Benchmark for curve " << curveID);
}

void DefaultCurve::buildMultiSectionCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                          const Date& asof, const DefaultCurveSpec& spec, const Loader& loader,
                                          map<string, QuantLib::ext::shared_ptr<DefaultCurve>>& defaultCurves) {
    LOG("Start building default curve of type MultiSection for curve " << curveID);

    std::vector<Handle<DefaultProbabilityTermStructure>> curves;
    std::vector<Handle<Quote>> recoveryRates;
    std::vector<Date> switchDates;

    for (auto const& s : config.multiSectionSourceCurveIds()) {
        auto it = defaultCurves.find(s);
        QL_REQUIRE(it != defaultCurves.end(),
                   "The multi section source curve " << s << " required for " << spec.name() << " was not found.");
        curves.push_back(Handle<DefaultProbabilityTermStructure>(it->second->creditCurve()->curve()));
        recoveryRates.push_back(Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(it->second->recoveryRate())));
    }

    for (auto const& d : config.multiSectionSwitchDates()) {
        switchDates.push_back(parseDate(d));
    }

    Handle<Quote> recoveryRate(QuantLib::ext::make_shared<SimpleQuote>(recoveryRate_));
    LOG("DefaultCurve: set up multi section curve with " << curves.size() << " sections");
    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
        Handle<DefaultProbabilityTermStructure>(QuantLib::ext::make_shared<QuantExt::MultiSectionDefaultCurve>(
            curves, recoveryRates, switchDates, recoveryRate, config.dayCounter(), config.extrapolation())));

    LOG("Finished building default curve of type MultiSection for curve " << curveID);
}

void DefaultCurve::buildTransitionMatrixCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                              const Date& asof, const DefaultCurveSpec& spec, const Loader& loader,
                                              map<string, QuantLib::ext::shared_ptr<DefaultCurve>>& defaultCurves) {
    LOG("Start building default curve of type TransitionMatrix for curve " << curveID);
    Size dim = config.states().size();
    QL_REQUIRE(dim >= 2,
               "DefaultCurve::buildTransitionMatrixCurve(): transition matrix dimension >= 2 required, found " << dim);
    Matrix transitionMatrix(dim, dim, Null<Real>());
    map<string, Size> stateIndex;
    for (Size i = 0; i < config.states().size(); ++i)
        stateIndex[config.states()[i]] = i;
    QL_REQUIRE(!config.cdsQuotes().empty(), "DefaultCurve::buildTransitionMatrixCurve(): not quotes given.");
    std::vector<std::string> tmp;
    std::transform(config.cdsQuotes().begin(), config.cdsQuotes().end(), std::back_inserter(tmp),
                   [](const std::pair<std::string, bool>& p) { return p.first; });
    auto wildcard = getUniqueWildcard(tmp);
    std::set<QuantLib::ext::shared_ptr<MarketDatum>> mdData;
    if (wildcard) {
        mdData = loader.get(*wildcard, asof);
    } else {
        for (auto const& q : config.cdsQuotes()) {
            if (auto m = loader.get(q, asof))
                mdData.insert(m);
        }
    }
    for (const auto& md : mdData) {
        QL_REQUIRE(md->instrumentType() == MarketDatum::InstrumentType::RATING,
                   "DefaultCurve::buildTransitionMatrixCurve(): quote instrument type must be RATING.");
        QuantLib::ext::shared_ptr<TransitionProbabilityQuote> q = QuantLib::ext::dynamic_pointer_cast<TransitionProbabilityQuote>(md);
        Size i = stateIndex[q->fromRating()];
        Size j = stateIndex[q->toRating()];
        transitionMatrix[i][j] = q->quote()->value();
    }
    for (Size i = 0; i < dim; ++i) {
        for (Size j = 0; j < dim; ++j) {
            QL_REQUIRE(transitionMatrix[i][j] != Null<Real>(),
                       "DefaultCurve::buildTransitionMatrixCurve():matrix element "
                           << config.states()[i] << " -> " << config.states()[j] << " missing in market data");
        }
    }
    Size initialStateIndex = stateIndex[config.initialState()];
    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
        Handle<DefaultProbabilityTermStructure>(QuantLib::ext::make_shared<QuantExt::GeneratorDefaultProbabilityTermStructure>(
            QuantExt::GeneratorDefaultProbabilityTermStructure::MatrixType::Transition, transitionMatrix,
            initialStateIndex, asof)));
    if (recoveryRate_ == Null<Real>())
        recoveryRate_ = 0.0;
    LOG("Finished building default curve of type TransitionMatrix for curve " << curveID);
}

void DefaultCurve::buildNullCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                  const Date& asof, const DefaultCurveSpec& spec) {
    LOG("Start building null default curve for " << curveID);
    if (recoveryRate_ == Null<Real>())
        recoveryRate_ = 0.0;
    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
        Handle<DefaultProbabilityTermStructure>(
            QuantLib::ext::make_shared<QuantLib::FlatHazardRate>(asof, 0.0, config.dayCounter())),
        QuantLib::Handle<QuantLib::YieldTermStructure>(),
        QuantLib::Handle<Quote>(QuantLib::ext::make_shared<QuantLib::SimpleQuote>(recoveryRate_)));
    LOG("Finished building default curve of type Null for curve " << curveID);
}

void DefaultCurve::buildYieldCurveAsDefaultCurve(const std::string& curveID, const DefaultCurveConfig::Config& config,
                                                 const Date& asof, const DefaultCurveSpec& spec,
                                                 map<string, QuantLib::ext::shared_ptr<YieldCurve>>& yieldCurves) {
    LOG("Start building default curve from yield curve for " << curveID);

    auto it = yieldCurves.find(config.reinterpretedYieldCurveID());
    QL_REQUIRE(it != yieldCurves.end(), "The yield curve, " << config.reinterpretedYieldCurveID()
                                                            << ", required in the building of the curve, "
                                                            << spec.name() << ", was not found.");
    QuantLib::ext::shared_ptr<YieldCurve> yieldCurve = it->second;
    if (recoveryRate_ == Null<Real>())
        recoveryRate_ = 0.0;

    curve_ = QuantLib::ext::make_shared<QuantExt::CreditCurve>(
        Handle<DefaultProbabilityTermStructure>(QuantLib::ext::make_shared<QuantExt::SurvivalProbabilityCurveFromYield>(
            yieldCurve->handle(config.reinterpretedYieldCurveID()),
            Handle<Quote>(QuantLib::ext::make_shared<SimpleQuote>(recoveryRate_)))));

    LOG("Finished building default curve from yield curve for " << curveID);
}

QuantExt::CreditCurve::RefData createRefData(const Period& indexTerm, const Date& startDate,
    const ext::shared_ptr<CdsConvention>& cdsConvention, Real runningSpread, bool eom)
{
    QuantExt::CreditCurve::RefData refData;
    refData.startDate = startDate;
    refData.indexTerm = indexTerm;
    refData.tenor = Period(cdsConvention->frequency());
    refData.calendar = cdsConvention->calendar();
    refData.convention = cdsConvention->paymentConvention();
    refData.termConvention = Unadjusted;
    refData.rule = cdsConvention->rule();
    refData.endOfMonth = eom;
    refData.runningSpread = runningSpread;
    refData.payConvention = cdsConvention->paymentConvention();
    refData.dayCounter = cdsConvention->dayCounter();
    if (cdsConvention->lastPeriodDayCounter() != DayCounter())
        refData.lastPeriodDayCounter = cdsConvention->lastPeriodDayCounter();
    refData.cashSettlementDays = cdsConvention->upfrontSettlementDays();

    return refData;
}

} // namespace data
} // namespace ore

/*
 Copyright (C) 2016 Quaternion Risk Management Ltd
 Copyright (C) 2021 Skandinaviska Enskilda Banken AB (publ)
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
#include <ored/utilities/instrumentparsers.hpp>
#include <ored/utilities/conventionparsers.hpp>
#include <ored/utilities/currencyparser.hpp>
#include <ored/portfolio/builders/capfloor.hpp>
#include <ored/portfolio/builders/cpicapfloor.hpp>
#include <ored/portfolio/builders/swap.hpp>
#include <ored/portfolio/builders/yoycapfloor.hpp>
#include <ored/portfolio/capfloor.hpp>
#include <ored/portfolio/durationadjustedcmslegdata.hpp>
#include <ored/portfolio/fixingdates.hpp>
#include <ored/portfolio/legdata.hpp>
#include <ored/utilities/log.hpp>
#include <ored/utilities/to_string.hpp>

#include <qle/utilities/fairrate.hpp>
#include <qle/cashflows/averageonindexedcoupon.hpp>
#include <qle/cashflows/overnightindexedcoupon.hpp>
#include <qle/cashflows/cappedflooredaveragebmacoupon.hpp>

#include <ql/experimental/coupons/strippedcapflooredcoupon.hpp>
#include <ql/instruments/capfloor.hpp>
#include <ql/instruments/compositeinstrument.hpp>
#include <ql/instruments/cpicapfloor.hpp>
#include <ql/instruments/inflationcapfloor.hpp>
#include <qle/indexes/inflationindexwrapper.hpp>

#include <boost/make_shared.hpp>

using namespace QuantLib;

namespace ore {
namespace data {

void CapFloor::build(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory) {

    DLOG("CapFloor::build() called for trade " << id() << ", leg type is " << legData_.legType());

    // ISDA taxonomy
    additionalData_["isdaAssetClass"] = string("Interest Rate");
    additionalData_["isdaBaseProduct"] = string("CapFloor");
    additionalData_["isdaSubProduct"] = string("");
    additionalData_["isdaTransaction"] = string("");

    QL_REQUIRE((legData_.legType() == LegType::Floating) || (legData_.legType() == LegType::CMS) ||
                   (legData_.legType() == LegType::DurationAdjustedCMS) || (legData_.legType() == LegType::CMSSpread) ||
                   (legData_.legType() == LegType::CPI) || (legData_.legType() == LegType::YY),
               "CapFloor build error, LegType must be Floating, CMS, DurationAdjustedCMS, CMSSpread, CPI or YY");

    QL_REQUIRE(caps_.size() > 0 || floors_.size() > 0, "CapFloor build error, no cap rates or floor rates provided");
    QuantLib::CapFloor::Type capFloorType;
    if (floors_.size() == 0) {
        capFloorType = QuantLib::CapFloor::Cap;
    } else if (caps_.size() == 0) {
        capFloorType = QuantLib::CapFloor::Floor;
    } else {
        capFloorType = QuantLib::CapFloor::Collar;
    }

    std::vector<LegInfo> legInfo;
    QuantLib::ext::shared_ptr<EngineBuilder> builder;
    std::string underlyingIndex;
    QuantLib::ext::shared_ptr<QuantLib::Instrument> qlInstrument;

    // Account for long / short multiplier. In the following we expect the qlInstrument to be set up
    // as a long cap resp. a long floor resp. as a collar which by definition is a long cap + short floor
    // (this is opposite to the definition of a leg with naked option = true!)
    // The isPayer flag in the leg data is ignored.
    Real multiplier = (parsePositionType(longShort_) == Position::Long ? 1.0 : -1.0);

    std::set<std::tuple<std::set<std::string>, std::string, std::string>> productModelEngines;

    QuantLib::ext::shared_ptr<SwapEngineBuilderBase> swapBuilder;
    if (engineFactory->engineData()->hasProduct("CapFloor_as_Swap")) {
        swapBuilder = QuantLib::ext::dynamic_pointer_cast<SwapEngineBuilderBase>(engineFactory->builder("CapFloor_as_Swap"));
    } else if(engineFactory->engineData()->hasProduct("Swap")) {
        swapBuilder = QuantLib::ext::dynamic_pointer_cast<SwapEngineBuilderBase>(engineFactory->builder("Swap"));
    }

    if (legData_.legType() == LegType::Floating) {

        QuantLib::ext::shared_ptr<FloatingLegData> floatData =
            QuantLib::ext::dynamic_pointer_cast<FloatingLegData>(legData_.concreteLegData());
        QL_REQUIRE(floatData, "Wrong LegType, expected Floating, got " << legData_.legType());
        underlyingIndex = floatData->index();
        Handle<IborIndex> hIndex =
            engineFactory->market()->iborIndex(underlyingIndex, engineFactory->configuration(MarketContext::pricing));
        QL_REQUIRE(!hIndex.empty(), "Could not find ibor index " << underlyingIndex << " in market.");
        QuantLib::ext::shared_ptr<IborIndex> index = hIndex.currentLink();
        bool isBma = QuantLib::ext::dynamic_pointer_cast<QuantExt::BMAIndexWrapper>(index) != nullptr;
        bool isOis = QuantLib::ext::dynamic_pointer_cast<QuantExt::OvernightIndex>(index) != nullptr;

        QL_REQUIRE(floatData->caps().empty() && floatData->floors().empty(),
                   "CapFloor build error, Floating leg section must not have caps and floors");

        if (!floatData->hasSubPeriods() || isOis || isBma) {
            // For the cases where we support caps and floors in the regular way, we build a floating leg with
            // the nakedOption flag set to true, this avoids maintaining all features in legs with associated
            // coupon pricers and at the same time in the QuaantLib::CapFloor instrument and pricing engine.
            // The only remaining unsupported case are ibor coupons with sub periods

            // Build plain floating leg for fair rate calculation (before applying caps/floors)
            {
                LegData plainLd = legData_;
                QuantLib::ext::shared_ptr<FloatingLegData> plainFld = QuantLib::ext::make_shared<FloatingLegData>(*floatData);
                plainFld->caps().clear();
                plainFld->floors().clear();
                plainFld->nakedOption() = false;
                plainLd.concreteLegData() = plainFld;
                plainFloatingLeg_ = engineFactory->legBuilder(plainLd.legType())
                                        ->buildLeg(plainLd, engineFactory, requiredFixings_,
                                                   engineFactory->configuration(MarketContext::pricing));
            }

            LegData tmpLegData = legData_;
            QuantLib::ext::shared_ptr<FloatingLegData> tmpFloatData = QuantLib::ext::make_shared<FloatingLegData>(*floatData);
            tmpFloatData->floors() = floors_;
            tmpFloatData->floorDates() = floorDates_;
            tmpFloatData->caps() = caps_;
            tmpFloatData->capDates() = capDates_;
            tmpFloatData->nakedOption() = true;
            tmpLegData.concreteLegData() = tmpFloatData;

            // We don't have to attach leg pricer for amc runs.
            // NPV of coupons are calculated within McMultiLegBaseEngine without a leg pricer
            auto mcType = engineFactory->engineData()->globalParameters().find("McType");
            bool attachLegPrcier = (
                (mcType == engineFactory->engineData()->globalParameters().end()) ||
                (mcType->second != "American")
            );

            legInfo.push_back({engineFactory->legBuilder(tmpLegData.legType())
                                ->buildLeg(tmpLegData, engineFactory, requiredFixings_,
                                           engineFactory->configuration(MarketContext::pricing), Null<Date>(), false,
                                           attachLegPrcier, &productModelEngines), legData_.currency(), false});
            addProductModelEngine(productModelEngines);

            // if both caps and floors are given, we have to use a payer leg, since in this case
            // the StrippedCappedFlooredCoupon used to extract the naked options assumes a long floor
            // and a short cap while we have documented a collar to be a short floor and long cap
            qlInstrument =
                QuantLib::ext::make_shared<QuantLib::Swap>(getLegs(legInfo), std::vector<bool>{!floors_.empty() && !caps_.empty()});
            if (swapBuilder) {
                qlInstrument->setPricingEngine(
                    swapBuilder->engine(parseCurrency(legData_.currency()), std::string(), std::string(), {}));
                setSensitivityTemplate(*swapBuilder);
                addProductModelEngine(*swapBuilder);
            } else {
                qlInstrument->setPricingEngine(
                    QuantLib::ext::make_shared<DiscountingSwapEngine>(engineFactory->market()->discountCurve(legData_.currency())));
            }
            maturity_ = CashFlows::maturityDate(legInfo.front().leg);
            maturityType_ = "Leg Maturity Date";
        } else {
            // For the cases where we don't have regular cap / floor support we treat the index approximately as an Ibor
            // index and build an QuantLib::CapFloor with associated pricing engine. The only remaining case where this
            // is done are Ibor subperiod coupons

            ALOG("CapFloor trade " << id() << " on sub periods Ibor (index = '" << underlyingIndex
                                   << "') built, will ignore sub periods feature");
            builder = engineFactory->builder(tradeType_);
            legInfo.push_back({makeIborLeg(legData_, index, engineFactory, true, Null<Date>(), &productModelEngines),
                               legData_.currency(), false});
            addProductModelEngine(productModelEngines);

            // If a vector of cap/floor rates are provided, ensure they align with the number of schedule periods
            if (floors_.size() > 1) {
                QL_REQUIRE(floors_.size() == legInfo[0].leg.size(),
                           "The number of floor rates provided does not match the number of schedule periods");
            }

            if (caps_.size() > 1) {
                QL_REQUIRE(caps_.size() == legInfo[0].leg.size(),
                           "The number of cap rates provided does not match the number of schedule periods");
            }

            // If one cap/floor rate is given, extend the vector to align with the number of schedule periods
            if (floors_.size() == 1)
                floors_.resize(legInfo[0].leg.size(), floors_[0]);

            if (caps_.size() == 1)
                caps_.resize(legInfo[0].leg.size(), caps_[0]);

            // Create QL CapFloor instrument
            qlInstrument = QuantLib::ext::make_shared<QuantLib::CapFloor>(capFloorType, legInfo[0].leg, caps_, floors_);

            QuantLib::ext::shared_ptr<CapFloorEngineBuilder> capFloorBuilder =
                QuantLib::ext::dynamic_pointer_cast<CapFloorEngineBuilder>(builder);
            qlInstrument->setPricingEngine(capFloorBuilder->engine(underlyingIndex));
            setSensitivityTemplate(*capFloorBuilder);
            addProductModelEngine(*capFloorBuilder);

            maturity_ = QuantLib::ext::dynamic_pointer_cast<QuantLib::CapFloor>(qlInstrument)->maturityDate();
            maturityType_ = "Floating Leg Maturity Date";
        }

    } else if (legData_.legType() == LegType::CMS) {

        QuantLib::ext::shared_ptr<CMSLegData> cmsData = QuantLib::ext::dynamic_pointer_cast<CMSLegData>(legData_.concreteLegData());
        QL_REQUIRE(cmsData, "Wrong LegType, expected CMS");

        underlyingIndex = cmsData->swapIndex();
        Handle<SwapIndex> hIndex =
            engineFactory->market()->swapIndex(underlyingIndex, swapBuilder->configuration(MarketContext::pricing));
        QL_REQUIRE(!hIndex.empty(), "Could not find swap index " << underlyingIndex << " in market.");

        QuantLib::ext::shared_ptr<SwapIndex> index = hIndex.currentLink();

        LegData tmpLegData = legData_;
        QuantLib::ext::shared_ptr<CMSLegData> tmpFloatData = QuantLib::ext::make_shared<CMSLegData>(*cmsData);
        tmpFloatData->floors() = floors_;
        tmpFloatData->floorDates() = floorDates_;
        tmpFloatData->caps() = caps_;
        tmpFloatData->capDates() = capDates_;
        tmpFloatData->nakedOption() = true;
        tmpLegData.concreteLegData() = tmpFloatData;
        legInfo.push_back({engineFactory->legBuilder(tmpLegData.legType())
                            ->buildLeg(tmpLegData, engineFactory, requiredFixings_,
                                       engineFactory->configuration(MarketContext::pricing), Null<Date>(), false, true,
                                       &productModelEngines), legData_.currency(), false});
        addProductModelEngine(productModelEngines);
        // if both caps and floors are given, we have to use a payer leg, since in this case
        // the StrippedCappedFlooredCoupon used to extract the naked options assumes a long floor
        // and a short cap while we have documented a collar to be a short floor and long cap
        qlInstrument = QuantLib::ext::make_shared<QuantLib::Swap>(getLegs(legInfo), std::vector<bool>{!floors_.empty() && !caps_.empty()});
        if (swapBuilder) {
            qlInstrument->setPricingEngine(
                swapBuilder->engine(parseCurrency(legData_.currency()), std::string(), std::string(), {}));
            setSensitivityTemplate(*swapBuilder);
            addProductModelEngine(*swapBuilder);
        } else {
            qlInstrument->setPricingEngine(QuantLib::ext::make_shared<DiscountingSwapEngine>(
                engineFactory->market()->discountCurve(legData_.currency())));
        }
        maturity_ = CashFlows::maturityDate(legInfo.front().leg);
        maturityType_ = "Leg Maturity Date";

    } else if (legData_.legType() == LegType::DurationAdjustedCMS) {
        auto cmsData = QuantLib::ext::dynamic_pointer_cast<DurationAdjustedCmsLegData>(legData_.concreteLegData());
        QL_REQUIRE(cmsData, "Wrong LegType, expected DurationAdjustedCmsLegData");
        LegData tmpLegData = legData_;
        auto tmpCmsData = QuantLib::ext::make_shared<DurationAdjustedCmsLegData>(*cmsData);
        tmpCmsData->floors() = floors_;
        tmpCmsData->floorDates() = floorDates_;
        tmpCmsData->caps() = caps_;
        tmpCmsData->capDates() = capDates_;
        tmpCmsData->nakedOption() = true;
        tmpLegData.concreteLegData() = tmpCmsData;
        legInfo.push_back({engineFactory->legBuilder(tmpLegData.legType())
                            ->buildLeg(tmpLegData, engineFactory, requiredFixings_,
                                       engineFactory->configuration(MarketContext::pricing), Null<Date>(), false, true,
                                       &productModelEngines), legData_.currency(), false});
        addProductModelEngine(productModelEngines);
        // if both caps and floors are given, we have to use a payer leg, since in this case
        // the StrippedCappedFlooredCoupon used to extract the naked options assumes a long floor
        // and a short cap while we have documented a collar to be a short floor and long cap
        qlInstrument = QuantLib::ext::make_shared<QuantLib::Swap>(getLegs(legInfo), std::vector<bool>{!floors_.empty() && !caps_.empty()});
        if (swapBuilder) {
            qlInstrument->setPricingEngine(
                swapBuilder->engine(parseCurrency(legData_.currency()), std::string(), std::string(), {}));
            setSensitivityTemplate(*swapBuilder);
            addProductModelEngine(*swapBuilder);
        } else {
            qlInstrument->setPricingEngine(QuantLib::ext::make_shared<DiscountingSwapEngine>(
                engineFactory->market()->discountCurve(legData_.currency())));
        }
        maturity_ = CashFlows::maturityDate(legInfo.front().leg);
    } else if (legData_.legType() == LegType::CMSSpread) {
        QuantLib::ext::shared_ptr<CMSSpreadLegData> cmsSpreadData =
            QuantLib::ext::dynamic_pointer_cast<CMSSpreadLegData>(legData_.concreteLegData());
        QL_REQUIRE(cmsSpreadData, "Wrong LegType, expected CMSSpread");
        LegData tmpLegData = legData_;
        QuantLib::ext::shared_ptr<CMSSpreadLegData> tmpFloatData = QuantLib::ext::make_shared<CMSSpreadLegData>(*cmsSpreadData);
        tmpFloatData->floors() = floors_;
        tmpFloatData->floorDates() = floorDates_;
        tmpFloatData->caps() = caps_;
        tmpFloatData->capDates() = capDates_;
        tmpFloatData->nakedOption() = true;
        tmpLegData.concreteLegData() = tmpFloatData;
        legInfo.push_back({engineFactory->legBuilder(tmpLegData.legType())
                            ->buildLeg(tmpLegData, engineFactory, requiredFixings_,
                                       engineFactory->configuration(MarketContext::pricing), Null<Date>(), false, true,
                                       &productModelEngines), legData_.currency(), false});
        addProductModelEngine(productModelEngines);
        // if both caps and floors are given, we have to use a payer leg, since in this case
        // the StrippedCappedFlooredCoupon used to extract the naked options assumes a long floor
        // and a short cap while we have documented a collar to be a short floor and long cap
        qlInstrument = QuantLib::ext::make_shared<QuantLib::Swap>(getLegs(legInfo), std::vector<bool>{!floors_.empty() && !caps_.empty()});
        if (swapBuilder) {
            qlInstrument->setPricingEngine(
                swapBuilder->engine(parseCurrency(legData_.currency()), std::string(), std::string(), {}));
            setSensitivityTemplate(*swapBuilder);
            addProductModelEngine(*swapBuilder);
        } else {
            qlInstrument->setPricingEngine(QuantLib::ext::make_shared<DiscountingSwapEngine>(
                engineFactory->market()->discountCurve(legData_.currency())));
        }
        maturity_ = CashFlows::maturityDate(legInfo.front().leg);
        maturityType_ = "Leg Maturity Date";
    } else if (legData_.legType() == LegType::CPI) {
        DLOG("CPI CapFloor Type " << capFloorType << " ID " << id());

        builder = engineFactory->builder("CpiCapFloor");

        QuantLib::ext::shared_ptr<CPILegData> cpiData = QuantLib::ext::dynamic_pointer_cast<CPILegData>(legData_.concreteLegData());
        QL_REQUIRE(cpiData, "Wrong LegType, expected CPI");

        underlyingIndex = cpiData->index();
        Handle<ZeroInflationIndex> zeroIndex = engineFactory->market()->zeroInflationIndex(
            underlyingIndex, builder->configuration(MarketContext::pricing));

        // the cpi leg uses the first schedule date as the start date, which only makes sense if there are at least
        // two dates in the schedule, otherwise the only date in the schedule is the pay date of the cf and a a separate
        // start date is expected; if both the separate start date and a schedule with more than one date is given
        Date startDate;
        Schedule schedule = makeSchedule(legData_.schedule());

        const string& start = cpiData->startDate();
        if (schedule.size() < 2) {
            QL_REQUIRE(!start.empty(), "Only one schedule date, a 'StartDate' must be given.");
            startDate = parseDate(start);
        } else if (!start.empty()) {
            DLOG("Schedule with more than 2 dates was provided. The first schedule date "
                 << io::iso_date(schedule.dates().front()) << " is used as the start date. The 'StartDate' of " << start
                 << " is not used.");
            startDate = schedule.dates().front();
        }

        Real baseCPI = cpiData->baseCPI();

        QuantLib::ext::shared_ptr<InflationSwapConvention> cpiSwapConvention = nullptr;

        auto inflationConventions = InstrumentConventions::instance().conventions()->get(
            underlyingIndex + "_INFLATIONSWAP", Convention::Type::InflationSwap);

        if (inflationConventions.first)
            cpiSwapConvention = QuantLib::ext::dynamic_pointer_cast<InflationSwapConvention>(inflationConventions.second);

        Period observationLag;
        if (cpiData->observationLag().empty()) {
            QL_REQUIRE(cpiSwapConvention, "observationLag is not specified in legData and couldn't find convention for "
                                              << underlyingIndex
                                              << ". Please add field to trade xml or add convention");
            DLOG("Build CPI Leg and use observation lag from standard inflationswap convention");
            observationLag = cpiSwapConvention->observationLag();
        } else {
            observationLag = parsePeriod(cpiData->observationLag());
        }

        CPI::InterpolationType interpolationMethod;
        if (cpiData->interpolation().empty()) {
            QL_REQUIRE(cpiSwapConvention, "observationLag is not specified in legData and couldn't find convention for "
                                              << underlyingIndex
                                              << ". Please add field to trade xml or add convention");
            DLOG("Build CPI Leg and use observation lag from standard inflationswap convention");
            interpolationMethod = cpiSwapConvention->interpolated() ? CPI::Linear : CPI::Flat;
        } else {
            interpolationMethod = parseObservationInterpolation(cpiData->interpolation());
        }

        Calendar cal = zeroIndex->fixingCalendar();
        BusinessDayConvention conv = Unadjusted; // not used in the CPI CapFloor engine

        QL_REQUIRE(!zeroIndex.empty(), "Zero Inflation Index is empty");

        legInfo.push_back({makeCPILeg(legData_, zeroIndex.currentLink(), engineFactory), legData_.currency(), false});


        // If any cap/floor rates are provided, ensure they align with the number of schedule periods
        vector < double> effectiveFloors_ = floors_;
        if (floors_.size() > 0) {
            effectiveFloors_.resize(legInfo[0].leg.size(), floors_.back());
            for (int d = 0; d < floorDates_.size(); d++) {
                QL_REQUIRE(floorDates_[d] == "",
                           "CPI CapFloor build error, start dates for cap rates or floor rates are not supported");
            }
        }

        vector<double> effectiveCaps_ = caps_;
        if (caps_.size() > 0) {
            effectiveCaps_.resize(legInfo[0].leg.size(), caps_.back());
            for (int d = 0; d < capDates_.size(); d++) {
                QL_REQUIRE(capDates_[d] == "",
                           "CPI CapFloor build error, start dates for cap rates or floor rates are not supported");
            }
        }

        QuantLib::ext::shared_ptr<CpiCapFloorEngineBuilder> capFloorBuilder =
            QuantLib::ext::dynamic_pointer_cast<CpiCapFloorEngineBuilder>(builder);

        // Create QL CPI CapFloor instruments and add to a composite
        qlInstrument = QuantLib::ext::make_shared<CompositeInstrument>();
        maturity_ = Date::minDate();
        for (Size i = 0; i < legInfo[0].leg.size(); ++i) {
            DLOG("Create composite " << i);
            Real nominal, gearing;
            Date paymentDate;
            QuantLib::ext::shared_ptr<QuantLib::CPICoupon> coupon =
                QuantLib::ext::dynamic_pointer_cast<QuantLib::CPICoupon>(legInfo[0].leg[i]);
            QuantLib::ext::shared_ptr<CPICashFlow> cashflow = QuantLib::ext::dynamic_pointer_cast<CPICashFlow>(legInfo[0].leg[i]);
            if (coupon) {
                nominal = coupon->nominal();
                gearing = coupon->fixedRate() * coupon->accrualPeriod();
                paymentDate = coupon->date();
            } else if (cashflow) {
                nominal = cashflow->notional();
                gearing = 1.0; // no gearing here
                paymentDate = cashflow->date();
            } else {
                QL_FAIL("Failed to interpret CPI flow");
            }

            if (capFloorType == QuantLib::CapFloor::Cap || capFloorType == QuantLib::CapFloor::Collar) {
                QuantLib::ext::shared_ptr<CPICapFloor> capfloor = QuantLib::ext::make_shared<CPICapFloor>(
                    Option::Call, nominal, startDate, baseCPI, paymentDate, cal, conv, cal, conv, effectiveCaps_[i], zeroIndex.currentLink(),
                    observationLag, interpolationMethod);
                capfloor->setPricingEngine(capFloorBuilder->engine(underlyingIndex));
                setSensitivityTemplate(*capFloorBuilder);
                addProductModelEngine(*capFloorBuilder);
                QuantLib::ext::dynamic_pointer_cast<QuantLib::CompositeInstrument>(qlInstrument)->add(capfloor, gearing);
                maturity_ = std::max(maturity_, capfloor->payDate());
                if (maturity_ == capfloor->payDate())
                    maturityType_ = "CapFloor Pay Date";
            }

            if (capFloorType == QuantLib::CapFloor::Floor || capFloorType == QuantLib::CapFloor::Collar) {
                // for collars we want a long cap, short floor
                Real sign = capFloorType == QuantLib::CapFloor::Floor ? 1.0 : -1.0;
                QuantLib::ext::shared_ptr<CPICapFloor> capfloor = QuantLib::ext::make_shared<CPICapFloor>(
                    Option::Put, nominal, startDate, baseCPI, paymentDate, cal, conv, cal, conv, effectiveFloors_[i], zeroIndex.currentLink(),
                    observationLag, interpolationMethod);
                capfloor->setPricingEngine(capFloorBuilder->engine(underlyingIndex));
                setSensitivityTemplate(*capFloorBuilder);
                addProductModelEngine(*capFloorBuilder);
                QuantLib::ext::dynamic_pointer_cast<QuantLib::CompositeInstrument>(qlInstrument)->add(capfloor, sign * gearing);
                maturity_ = std::max(maturity_, capfloor->payDate());
                if (maturity_ == capfloor->payDate())
                    maturityType_ = "CapFloor Pay Date";
            }
        }

    } else if (legData_.legType() == LegType::YY) {
        builder = engineFactory->builder("YYCapFloor");

        QuantLib::ext::shared_ptr<YoYLegData> yyData = QuantLib::ext::dynamic_pointer_cast<YoYLegData>(legData_.concreteLegData());
        QL_REQUIRE(yyData, "Wrong LegType, expected YY");

        underlyingIndex = yyData->index();
        Handle<YoYInflationIndex> yoyIndex;
        // look for yoy inflation index
        yoyIndex =
            engineFactory->market()->yoyInflationIndex(underlyingIndex, builder->configuration(MarketContext::pricing));

        // we must have either an yoy or a zero inflation index in the market, if no yoy curve, get the zero
        // and create a yoy index from it
        if (yoyIndex.empty()) {
            Handle<ZeroInflationIndex> zeroIndex = engineFactory->market()->zeroInflationIndex(
                underlyingIndex, builder->configuration(MarketContext::pricing));
            QL_REQUIRE(!zeroIndex.empty(), "Could not find inflation index (of type either zero or yoy) "
                                               << underlyingIndex << " in market.");
            yoyIndex = Handle<YoYInflationIndex>(QuantLib::ext::make_shared<QuantExt::YoYInflationIndexWrapper>(
                zeroIndex.currentLink()));
        }

        legInfo.push_back({makeYoYLeg(legData_, yoyIndex.currentLink(), engineFactory), legData_.currency(), false});

        // If any cap/floor rates are provided, ensure they align with the number of schedule periods
        vector<double> effectiveFloors_ = floors_;
        if (floors_.size() > 0) {
            effectiveFloors_.resize(legInfo[0].leg.size(), floors_.back());
            for (int d = 0; d < floorDates_.size(); d++) {
                QL_REQUIRE(floorDates_[d] == "",
                           "YoY CapFloor build error, start dates for cap rates or floor rates are not supported");
            }
        }

        vector<double> effectiveCaps_ = caps_;
        if (caps_.size() > 0) {
            effectiveCaps_.resize(legInfo[0].leg.size(), caps_.back());
            DLOG(capDates_.back().c_str());
            DLOG(legInfo[0].leg.size());
            for (int d = 0; d < capDates_.size(); d++) {
                QL_REQUIRE(capDates_[d] == "",
                           "YoY CapFloor build error, start dates for cap rates or floor rates are not supported");
            }
        }

        // Create QL YoY Inflation CapFloor instrument
        if (capFloorType == QuantLib::CapFloor::Cap) {
            qlInstrument = QuantLib::ext::shared_ptr<YoYInflationCapFloor>(new YoYInflationCap(legInfo[0].leg, effectiveCaps_));
        } else if (capFloorType == QuantLib::CapFloor::Floor) {
            qlInstrument =
                QuantLib::ext::shared_ptr<YoYInflationCapFloor>(new YoYInflationFloor(legInfo[0].leg, effectiveFloors_));
        } else if (capFloorType == QuantLib::CapFloor::Collar) {
            qlInstrument = QuantLib::ext::shared_ptr<YoYInflationCapFloor>(new YoYInflationCapFloor(
                QuantLib::YoYInflationCapFloor::Collar, legInfo[0].leg, effectiveCaps_, effectiveFloors_));
        } else {
            QL_FAIL("unknown YoYInflation cap/floor type");
        }

        QuantLib::ext::shared_ptr<YoYCapFloorEngineBuilder> capFloorBuilder =
            QuantLib::ext::dynamic_pointer_cast<YoYCapFloorEngineBuilder>(builder);
        qlInstrument->setPricingEngine(capFloorBuilder->engine(underlyingIndex));
        setSensitivityTemplate(*capFloorBuilder);
        addProductModelEngine(*capFloorBuilder);
        // Wrap the QL instrument in a vanilla instrument

        maturity_ = QuantLib::ext::dynamic_pointer_cast<QuantLib::YoYInflationCapFloor>(qlInstrument)->maturityDate();
        maturityType_ = "YoY Leg Maturity Date";
    } else {
        QL_FAIL("Invalid legType " << legData_.legType() << " for CapFloor");
    }

    // Fill in remaining Trade member data

    QL_REQUIRE(legInfo.size() == 1, "internal error, expected one leg in cap floor builder, got " << legInfo.size());
    npvCurrency_ = legData_.currency();
    notionalCurrency_ = legData_.currency();
    notional_ = currentNotional(legInfo[0].leg);

    // add premiums

    std::vector<QuantLib::ext::shared_ptr<Instrument>> additionalInstruments;
    std::vector<Real> additionalMultipliers;
    string discountCurve = envelope().additionalField("discount_curve", false, std::string());
    instrument_ = QuantLib::ext::make_shared<VanillaInstrument>(
        qlInstrument, multiplier, additionalInstruments, additionalMultipliers, legInfo);
    Date lastPremiumDate =
        instrument_->addPremiums(multiplier, premiumData_, -multiplier,
                    parseCurrency(legData_.currency()), discountCurve, engineFactory,
                    engineFactory->configuration(MarketContext::pricing), builder ? builder : swapBuilder);
    maturity_ = std::max(maturity_, lastPremiumDate);
    if (maturity_ == lastPremiumDate)
        maturityType_ = "Last Premium Date";

    // axdd required fixings
    auto fdg = QuantLib::ext::make_shared<FixingDateGetter>(requiredFixings_, engineFactory->market(), maturity_);
    for (auto const& info : legInfo)
        addToRequiredFixings(info.leg, fdg);

    Date startDate = Date::maxDate();
    for (auto const& info : legInfo) {
        const auto& l = info.leg;
        if (!l.empty()) {
            startDate = std::min(startDate, l.front()->date());
            QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(l.front());
            if (coupon)
                startDate = std::min(startDate, coupon->accrualStartDate());
        }
    }

    additionalData_["startDate"] = to_string(startDate);

    // Store discount curve for fair rate calculation
    {
        auto configuration = engineFactory->configuration(MarketContext::pricing);
        std::string discountCurveName = envelope().additionalField("discount_curve", false);
        Currency ccy = parseCurrency(legData_.currency());
        if (discountCurveName.empty()) {
            discountCurve_ = engineFactory->market()->discountCurve(ccy.code(), configuration);
        } else {
            discountCurve_ = indexOrYieldCurve(engineFactory->market(), discountCurveName, configuration);
        }
        std::string securitySpread = envelope().additionalField("security_spread", false);
        if (!securitySpread.empty()) {
            discountCurve_ = Handle<YieldTermStructure>(
                QuantLib::ext::make_shared<ZeroSpreadedTermStructure>(
                    discountCurve_,
                    engineFactory->market()->securitySpread(securitySpread, configuration)));
        }
    }
}

const std::map<std::string, QuantLib::ext::any>& CapFloor::additionalData() const {
    const auto legInfo = instrument_ ? instrument_->legInfo() : std::vector<LegInfo>{};
    // use the build time as of date to determine current notionals
    Date asof = Settings::instance().evaluationDate();

    additionalData_["legType"] = ore::data::to_string(legData_.legType());
    additionalData_["isPayer"] = legData_.isPayer();
    additionalData_["notionalCurrency"] = legData_.currency();
    for (Size j = 0; !legInfo.empty() && j < legInfo[0].leg.size(); ++j) {
        QuantLib::ext::shared_ptr<CashFlow> flow = legInfo[0].leg[j];
        QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(flow);
        // pick flow with the earliest future accrual period end date on this leg
        if ((coupon && coupon->accrualEndDate() > asof) || flow->date() > asof) {
            if (coupon) {
                Real currentNotional = 0;
                try {
                    currentNotional = coupon->nominal();
                } catch (std::exception& e) {
                    ALOG("current notional could not be determined for trade " << id()
                                                                               << ", set to zero: " << e.what());
                }
                additionalData_["currentNotional"] = currentNotional;

                QuantLib::ext::shared_ptr<FloatingRateCoupon> frc = QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(flow);
                if (frc) {
                    additionalData_["index"] = frc->index()->name();
                }
            }
            break;
        }
    }
    if (!legInfo.empty() && legInfo[0].leg.size() > 0) {
        QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(legInfo[0].leg[0]);
        if (coupon) {
            Real originalNotional = 0.0;
            try {
                originalNotional = coupon->nominal();
            } catch (std::exception& e) {
                ALOG("original nominal could not be determined for trade " << id() << ", set to zero: " << e.what());
            }
            additionalData_["originalNotional"] = originalNotional;
        }
    }

    vector<Real> amounts;
    vector<Date> paymentDates;
    vector<Real> currentNotionals;
    vector<Rate> rates;
    vector<Date> fixingDates;
    vector<Rate> indexFixings;
    vector<Spread> spreads;
    vector<Rate> caps;
    vector<Rate> effectiveCaps;
    vector<Volatility> capletVols;
    vector<Volatility> effectiveCapletVols;
    vector<Real> capletAmounts;
    vector<Rate> floors;
    vector<Rate> effectiveFloors;
    vector<Volatility> floorletVols;
    vector<Volatility> effectiveFloorletVols;
    vector<Real> floorletAmounts;

    try {
        if (!legInfo.empty()) {
            for (const auto& flow : legInfo[0].leg) {
                QuantLib::ext::shared_ptr<Coupon> coupon = QuantLib::ext::dynamic_pointer_cast<Coupon>(flow);
                // pick flow with the earliest future accrual period end date on this leg
                auto date = (coupon) ? coupon->accrualEndDate() : flow->date();
                if (date > asof) {
                    amounts.push_back(flow->amount());
                    paymentDates.push_back(flow->date());
                    if (coupon) {
                        currentNotionals.push_back(coupon->nominal());
                        rates.push_back(coupon->rate());
                        QuantLib::ext::shared_ptr<FloatingRateCoupon> frc =
                            QuantLib::ext::dynamic_pointer_cast<FloatingRateCoupon>(flow);
                        if (frc) {
                            fixingDates.push_back(frc->fixingDate());

                            // indexFixing for overnight indices
                            if (auto on = QuantLib::ext::dynamic_pointer_cast<QuantExt::AverageONIndexedCoupon>(frc)) {
                                indexFixings.push_back((on->rate() - on->spread()) / on->gearing());
                            } else if (auto on = QuantLib::ext::dynamic_pointer_cast<QuantExt::OvernightIndexedCoupon>(frc)) {
                                indexFixings.push_back((on->rate() - on->effectiveSpread()) / on->gearing());
                            } else if (auto c =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredOvernightIndexedCoupon>(
                                               frc)) {
                                indexFixings.push_back((c->underlying()->rate() - c->underlying()->effectiveSpread()) /
                                                       c->underlying()->gearing());
                            } else if (auto c =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredAverageONIndexedCoupon>(
                                               frc)) {
                                indexFixings.push_back((c->underlying()->rate() - c->underlying()->spread()) /
                                                       c->underlying()->gearing());
                            }
                            // indexFixing for BMA and subPeriod Coupons
                            else if (auto c = QuantLib::ext::dynamic_pointer_cast<QuantLib::AverageBMACoupon>(frc)) {
                                indexFixings.push_back((c->rate() - c->spread()) / c->gearing());
                            } else if (auto c =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredAverageBMACoupon>(frc)) {
                                indexFixings.push_back((c->underlying()->rate() - c->underlying()->spread()) /
                                                       c->underlying()->gearing());
                            } else if (auto sp = QuantLib::ext::dynamic_pointer_cast<QuantExt::SubPeriodsCoupon1>(frc))
                                indexFixings.push_back((sp->rate() - sp->spread()) / sp->gearing());
                            else {
                                // this sets indexFixing to the last single overnight fixing
                                indexFixings.push_back(frc->indexFixing());
                            }

                            spreads.push_back(frc->spread());

                            // The below code adds cap/floor levels, vols, and amounts
                            // for capped/floored Ibor coupons and overnight coupons
                            QuantLib::ext::shared_ptr<CashFlow> c = flow;
                            if (auto strippedCfc = QuantLib::ext::dynamic_pointer_cast<StrippedCappedFlooredCoupon>(flow)) {
                                c = strippedCfc->underlying();
                            }

                            if (auto cfc = QuantLib::ext::dynamic_pointer_cast<CappedFlooredCoupon>(c)) {
                                // enfore coupon pricer to hold the results of the current coupon
                                cfc->deepUpdate();
                                cfc->amount();
                                QuantLib::ext::shared_ptr<IborCouponPricer> pricer =
                                    QuantLib::ext::dynamic_pointer_cast<IborCouponPricer>(cfc->pricer());
                                if (pricer && (cfc->fixingDate() > asof)) {
                                    // We write the vols if an Ibor coupon pricer is found and the fixing date is in the
                                    // future
                                    if (cfc->isCapped()) {
                                        caps.push_back(cfc->cap());
                                        const Rate effectiveCap = cfc->effectiveCap();
                                        effectiveCaps.push_back(effectiveCap);
                                        capletVols.push_back(
                                            pricer->capletVolatility()->volatility(cfc->fixingDate(), effectiveCap));
                                        capletAmounts.push_back(pricer->capletRate(effectiveCap) *
                                                                coupon->accrualPeriod() * coupon->nominal());
                                    }
                                    if (cfc->isFloored()) {
                                        floors.push_back(cfc->floor());
                                        const Rate effectiveFloor = cfc->effectiveFloor();
                                        effectiveFloors.push_back(effectiveFloor);
                                        floorletVols.push_back(
                                            pricer->capletVolatility()->volatility(cfc->fixingDate(), effectiveFloor));
                                        floorletAmounts.push_back(pricer->floorletRate(effectiveFloor) *
                                                                  coupon->accrualPeriod() * coupon->nominal());
                                    }
                                }
                            } else if (auto tmp =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredOvernightIndexedCoupon>(
                                               c)) {
                                tmp->deepUpdate();
                                tmp->amount();
                                QuantLib::ext::shared_ptr<QuantExt::CappedFlooredOvernightIndexedCouponPricer> pricer =
                                    QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredOvernightIndexedCouponPricer>(
                                        tmp->pricer());
                                if (pricer && (tmp->fixingDate() > asof)) {
                                    if (tmp->isCapped()) {
                                        caps.push_back(tmp->cap());
                                        const Rate effectiveCap = tmp->effectiveCap();
                                        effectiveCaps.push_back(effectiveCap);
                                        capletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveCap));
                                        capletAmounts.push_back(pricer->capletRate(effectiveCap) *
                                                                coupon->accrualPeriod() * coupon->nominal());
                                        effectiveCapletVols.push_back(tmp->effectiveCapletVolatility());
                                    }
                                    if (tmp->isFloored()) {
                                        floors.push_back(tmp->floor());
                                        const Rate effectiveFloor = tmp->effectiveFloor();
                                        effectiveFloors.push_back(effectiveFloor);
                                        floorletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveFloor));
                                        floorletAmounts.push_back(pricer->floorletRate(effectiveFloor) *
                                                                  coupon->accrualPeriod() * coupon->nominal());
                                        effectiveFloorletVols.push_back(tmp->effectiveFloorletVolatility());
                                    }
                                }
                            } else if (auto tmp =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredAverageONIndexedCoupon>(
                                               c)) {
                                tmp->deepUpdate();
                                tmp->amount();
                                QuantLib::ext::shared_ptr<QuantExt::CapFlooredAverageONIndexedCouponPricer> pricer =
                                    QuantLib::ext::dynamic_pointer_cast<QuantExt::CapFlooredAverageONIndexedCouponPricer>(
                                        tmp->pricer());
                                if (pricer && (tmp->fixingDate() > asof)) {
                                    if (tmp->isCapped()) {
                                        caps.push_back(tmp->cap());
                                        const Rate effectiveCap = tmp->effectiveCap();
                                        effectiveCaps.push_back(effectiveCap);
                                        capletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveCap));
                                        capletAmounts.push_back(pricer->capletRate(effectiveCap) *
                                                                coupon->accrualPeriod() * coupon->nominal());
                                        effectiveCapletVols.push_back(tmp->effectiveCapletVolatility());
                                    }
                                    if (tmp->isFloored()) {
                                        floors.push_back(tmp->floor());
                                        const Rate effectiveFloor = tmp->effectiveFloor();
                                        effectiveFloors.push_back(effectiveFloor);
                                        floorletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveFloor));
                                        floorletAmounts.push_back(pricer->floorletRate(effectiveFloor) *
                                                                  coupon->accrualPeriod() * coupon->nominal());
                                        effectiveFloorletVols.push_back(tmp->effectiveFloorletVolatility());
                                    }
                                }

                            } else if (auto tmp =
                                           QuantLib::ext::dynamic_pointer_cast<QuantExt::CappedFlooredAverageBMACoupon>(c)) {
                                tmp->deepUpdate();
                                tmp->amount();
                                QuantLib::ext::shared_ptr<QuantExt::CapFlooredAverageBMACouponPricer> pricer =
                                    QuantLib::ext::dynamic_pointer_cast<QuantExt::CapFlooredAverageBMACouponPricer>(
                                        tmp->pricer());
                                if (pricer && (tmp->fixingDate() > asof)) {
                                    if (tmp->isCapped()) {
                                        caps.push_back(tmp->cap());
                                        const Rate effectiveCap = tmp->effectiveCap();
                                        effectiveCaps.push_back(effectiveCap);
                                        capletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveCap));
                                        capletAmounts.push_back(pricer->capletRate(effectiveCap) *
                                                                coupon->accrualPeriod() * coupon->nominal());
                                        effectiveCapletVols.push_back(tmp->effectiveCapletVolatility());
                                    }
                                    if (tmp->isFloored()) {
                                        floors.push_back(tmp->floor());
                                        const Rate effectiveFloor = tmp->effectiveFloor();
                                        effectiveFloors.push_back(effectiveFloor);
                                        floorletVols.push_back(
                                            pricer->capletVolatility()->volatility(tmp->fixingDate(), effectiveFloor));
                                        floorletAmounts.push_back(pricer->floorletRate(effectiveFloor) *
                                                                  coupon->accrualPeriod() * coupon->nominal());
                                        effectiveFloorletVols.push_back(tmp->effectiveFloorletVolatility());
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        additionalData_["amounts"] = amounts;
        additionalData_["paymentDates"] = paymentDates;
        additionalData_["currentNotionals"] = currentNotionals;
        additionalData_["rates"] = rates;
        additionalData_["fixingDates"] = fixingDates;
        additionalData_["indexFixings"] = indexFixings;
        additionalData_["spreads"] = spreads;
        if (caps.size() > 0) {
            additionalData_["caps"] = caps;
            additionalData_["effectiveCaps"] = effectiveCaps;
            additionalData_["capletVols"] = capletVols;
            additionalData_["capletAmounts"] = capletAmounts;
            additionalData_["effectiveCapletVols"] = effectiveCapletVols;
        }
        if (floors.size() > 0) {
            additionalData_["floors"] = floors;
            additionalData_["effectiveFloors"] = effectiveFloors;
            additionalData_["floorletVols"] = floorletVols;
            additionalData_["floorletAmounts"] = floorletAmounts;
            additionalData_["effectiveFloorletVols"] = effectiveFloorletVols;
        }

    } catch (std::exception& e) {
        ALOG("error getting additional data for capfloor trade " << id() << ". " << e.what());
    }

    // Compute ATM forward of the underlying floating leg
    if (legData_.legType() == LegType::Floating &&
        !plainFloatingLeg_.empty() && !discountCurve_.empty()) {
        try {
            auto [atmForward, spreadCorrection] = QuantExt::fairRate(
                {plainFloatingLeg_}, {false}, {discountCurve_}, {1.0});
            additionalData_["atmForward"] = std::abs(atmForward);
            additionalData_["spreadCorrection"] = spreadCorrection;
        } catch (const std::exception& e) {
            DLOG("Could not compute atmForward for CapFloor " << id() << ": " << e.what());
        }
    }

    return additionalData_;
}

void CapFloor::fromXML(XMLNode* node) {
    Trade::fromXML(node);
    XMLNode* capFloorNode = XMLUtils::getChildNode(node, "CapFloorData");
    longShort_ = XMLUtils::getChildValue(capFloorNode, "LongShort", true);
    legData_.fromXML(XMLUtils::getChildNode(capFloorNode, "LegData"));
    caps_ = XMLUtils::getChildrenValuesWithAttributes<Real>(capFloorNode, "Caps", "Cap", "startDate", capDates_,
                                                            &parseReal);
    floors_ = XMLUtils::getChildrenValuesWithAttributes<Real>(capFloorNode, "Floors", "Floor", "startDate", floorDates_,
                                                              &parseReal);
    premiumData_.fromXML(capFloorNode);
}

XMLNode* CapFloor::toXML(XMLDocument& doc) const {
    XMLNode* node = Trade::toXML(doc);
    XMLNode* capFloorNode = doc.allocNode("CapFloorData");
    XMLUtils::appendNode(node, capFloorNode);
    XMLUtils::addChild(doc, capFloorNode, "LongShort", longShort_);
    XMLUtils::appendNode(capFloorNode, legData_.toXML(doc));
    XMLUtils::addChildrenWithOptionalAttributes(doc, capFloorNode, "Caps", "Cap", caps_, "startDate", capDates_);
    XMLUtils::addChildrenWithOptionalAttributes(doc, capFloorNode, "Floors", "Floor", floors_, "startDate",
                                                floorDates_);
    XMLUtils::appendNode(capFloorNode, premiumData_.toXML(doc));
    return node;
}

} // namespace data
} // namespace ore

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

/*! \file portfolio/swaption.hpp
    \brief Swaption data model and serialization
    \ingroup tradedata
*/

#pragma once

#include <ored/utilities/modelparsers.hpp>
#include <ored/portfolio/optiondata.hpp>
#include <ored/portfolio/swap.hpp>

#include <ql/instruments/swaption.hpp>

#include <map>

namespace QuantExt {
class MultiLegOption;
}

namespace ore {
namespace data {

class SwaptionEngineBuilder;

//! Lower notional bound schedule, i.e. the minimum notional outstanding from each start date onwards
struct NotionalBoundSchedule {
    NotionalBoundSchedule() = default;
    NotionalBoundSchedule(const std::vector<double>& bounds, const std::vector<std::string>& startDates)
        : bounds(bounds), startDates(startDates) {}

    std::vector<double> bounds;
    std::vector<std::string> startDates;
};

//! Notional bound schedules keyed by currency, the empty key applying to a single currency trade
using NotionalBoundSchedules = std::map<std::string, NotionalBoundSchedule>;

//! Serializable Swaption
/*!
  \ingroup tradedata
*/
class Swaption : public Trade {
public:
    Swaption() : Trade("Swaption") {}
    Swaption(const Envelope& env, const OptionData& optionData, const vector<LegData>& legData,
             const NotionalBoundSchedules& lowerNotionalBounds = {})
        : Trade("Swaption", env), optionData_(optionData), legData_(legData),
          lowerNotionalBounds_(lowerNotionalBounds) {}

    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override;

    //! \name Inspectors
    //@{
    const OptionData& optionData() const { return optionData_; }
    const vector<LegData>& legData() { return legData_; }
    const NotionalBoundSchedules& lowerNotionalBounds() const { return lowerNotionalBounds_; }
    //@}

    //! \name Serialisation
    //@{
    virtual void fromXML(XMLNode* node) override;
    virtual XMLNode* toXML(XMLDocument& doc) const override;
    //@}

    QuantLib::Real notional(NotionalType type = NotionalType::Default) const override;
    const std::map<std::string, QuantLib::ext::any>& additionalData() const override;

    bool isExercised() const;

    std::map<AssetClass, std::set<std::string>>
    underlyingIndices(const QuantLib::ext::shared_ptr<ReferenceDataManager>& referenceDataManager = nullptr) const override;

private:
    OptionData optionData_;
    vector<LegData> legData_;
    NotionalBoundSchedules lowerNotionalBounds_;

    //! build underlying swaps for exposure simulation
    std::vector<QuantLib::ext::shared_ptr<InstrumentWrapper>>
    buildUnderlyingSwaps(const QuantLib::ext::shared_ptr<PricingEngine>&, const std::vector<Date>&, const bool isXccy);

    //! build underlying swaps for calibation under delta-gamma-adjusted method
    std::vector<QuantLib::ext::shared_ptr<QuantLib::Swaption>>
    buildRepresentativeSwaptions(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                                 const std::string& qualifier);

    //! build a zero cashflow plus any unconditional premiums, used when no exercise date is alive
    void buildWithoutAliveExercise(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                                   const std::string& discountCurve, const QuantLib::Date& today);

    //! build as a partial Bermudan swaption, i.e. as the basket of Bermudans replicating the notional bounds
    void buildPartialBermudan(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory,
                              const std::string& discountCurve, const QuantLib::Date& today, const bool isXccy,
                              std::vector<LegInfo> legInfo);

    //! get the builder for builderType, falling back to builderTypeFallback if it does not handle the instrument
    QuantLib::ext::shared_ptr<SwaptionEngineBuilder>
    resolveEngineBuilder(const QuantLib::ext::shared_ptr<EngineFactory>& engineFactory, const std::string& builderType,
                         const std::string& builderTypeFallback, const QuantExt::MultiLegOption& instrument) const;

    QuantLib::ext::shared_ptr<ore::data::Swap> underlying_;
    QuantLib::ext::shared_ptr<ExerciseBuilder> exerciseBuilder_;
    Position::Type positionType_;
    Exercise::Type exerciseType_;
    Settlement::Type settlementType_;
    Settlement::Method settlementMethod_;
};

//! utility function to get different currencies and legs per currency
std::pair<std::vector<std::string>, std::vector<std::vector<Leg>>>
getLegsPerCurrency(const std::vector<Leg>& legs, const std::vector<std::string>& currencies);

//! utility function to extract index from underlying legs
std::vector<QuantLib::ext::shared_ptr<InterestRateIndex>> getInterestRateIndexFromLegs(const std::vector<Leg>& legs);

//! utility function to determine calibration strikes from legs, simple approach
std::vector<QuantLib::Real> getCalibrationStrikesFromLegs(const std::vector<Leg>& legs,
                                                          const std::vector<QuantLib::Date>& dates);


} // namespace data
} // namespace ore

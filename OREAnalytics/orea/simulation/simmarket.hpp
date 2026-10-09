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

/*! \file simulation/simmarket.hpp
    \brief A Market class that can be Simulated
    \ingroup simulation
*/

#pragma once

#include <orea/scenario/aggregationscenariodata.hpp>
#include <ored/configuration/conventions.hpp>
#include <ored/marketdata/marketimpl.hpp>

namespace ore {
namespace analytics {
using namespace ore::data;

//! Simulation Market
/*!
  A Simulation Market is a MarketImpl which is used for pricing under scenarios.
  It has an update method which is used to generate or retrieve a new market scenario,
  to apply the scenario to its term structures and to notify all termstructures and
  instruments of this change so that the instruments are recalculated with the NPV call.

  \ingroup simulation
 */
class SimMarket : public ore::data::MarketImpl {
public:
    explicit SimMarket(const bool handlePseudoCurrencies) : MarketImpl(handlePseudoCurrencies), numeraireRatio_(1.0) {}

    /*! Generate or retrieve next market scenario, update market, notify termstructures and update fixings.
        Some scenario generators require the date input (e.g. CrossAssetModelScenarioGenerator) */
    void update(const QuantLib::Date& d = QuantLib::Date());

    //! 1  Observable settings depending on selected mode, before we update the market
    virtual void preUpdate() = 0;

    //! 2  Update eval date to the given date
    virtual void updateDate(const Date&) = 0;

    //! 3a Get next scenario without applying it and return the scenario date.
    virtual Date loadNextScenario(const QuantLib::Date& d = QuantLib::Date()) = 0;

    //! 3b Apply scenario from 3a
    virtual void applyLoadedScenario() = 0;

    /*! 3  loadNextScenario() then applyLoadedScenario() */
    void updateScenario(const QuantLib::Date& d = QuantLib::Date());

    //! 4  Observable reset depending on selected mode, instrument updates
    virtual void postUpdate() = 0;

    //! Update aggregation scenario data
    virtual void updateAsd() = 0;

    //! Return current numeraire value
    Real numeraireRatio() { return numeraireRatio_; }

    //! Return current scenario label, if any.
    const std::string& label() { return label_; }

    //! Reset sim market to initial state
    virtual void reset() = 0;

protected:
    Real numeraireRatio_ = 1.0;
    Real logdqdp_ = 0.0;
    std::string label_;
};
} // namespace analytics
} // namespace ore

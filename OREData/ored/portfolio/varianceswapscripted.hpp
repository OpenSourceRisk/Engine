/*
 Copyright (C) 2020 Quaternion Risk Management Ltd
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

/*! \file ored/portfolio/varianceswapscripted.hpp
    \brief variance swap wrapper for scripted trade
    \ingroup portfolio
*/

#pragma once

#include <ored/portfolio/scriptedtrade.hpp>

#include <ored/portfolio/optiondata.hpp>
#include <ored/portfolio/tradestrike.hpp>

namespace ore {
namespace data {

class Underlying;

class VarianceSwapScripted : public ScriptedTrade {
public:
    explicit VarianceSwapScripted(const std::string& tradeType = "VarianceSwapScripted") : ScriptedTrade(tradeType) {}
    VarianceSwapScripted(const string& startDate, const string& endDate, const string& currency,
        double notional, const string& calendar, const QuantLib::ext::shared_ptr<Underlying>& underlying,
        const string& longShort, const double& strike, const string& momentType,
        const double& cap, const double& floor, const bool& nakedOption, const PremiumData& premium)
        : startDate_(startDate), endDate_(endDate), currency_(currency), notional_(notional), calendar_(calendar),
        underlying_(underlying), longShort_(longShort), strike_(strike), momentType_(momentType),
        cap_(cap), floor_(floor), nakedOption_(nakedOption), premium_(premium) {
        initIndices();
    }
    void build(const QuantLib::ext::shared_ptr<EngineFactory>&) override;
    void setIsdaTaxonomyFields() override;
    void fromXML(XMLNode* node) override;
    XMLNode* toXML(XMLDocument& doc) const override;

protected:
    void initIndices();
    string startDate_;
    string endDate_;
    string currency_;
    double notional_;
    string calendar_;
    QuantLib::ext::shared_ptr<Underlying> underlying_;
    string longShort_;
    double strike_;
    string momentType_;
    
    // FIXME pending 'addPastDividends' handling

    double cap_;
    double floor_;
    bool nakedOption_;
    PremiumData premium_;
};

} // namespace data
} // namespace ore

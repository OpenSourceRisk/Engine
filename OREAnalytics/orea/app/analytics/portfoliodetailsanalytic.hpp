/*
 Copyright (C) 2024 Quaternion Risk Management Ltd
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

/*! \file orea/app/analytics/portfoliodetailsanalytic.hpp
    \brief Portfolio details analytic
*/

#pragma once

#include <orea/app/analytic.hpp>
#include <orea/app/inputvariables.hpp>
#include <orea/app/portfolioanalyser.hpp>

namespace ore {
namespace analytics {

class InputParameters;

struct PortfolioDetailsVariables : public InputVariables {
    void loadVariablesImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs) override;
};

class PortfolioDetailsAnalyticImpl : public Analytic::Impl {
public:
    static constexpr const char* LABEL = "PORTFOLIO_DETAILS";

    PortfolioDetailsAnalyticImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs)
        : Analytic::Impl(inputs, QuantLib::ext::make_shared<PortfolioDetailsVariables>()) {
        setLabel(LABEL);
    }

    void runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
                     const std::set<std::string>& runTypes = {}) override;

protected:
    QuantLib::ext::shared_ptr<PortfolioAnalyser> portfolioAnalyser_;

private:
    void addUnderlyingIndicesReport() const;
};

class PortfolioDetailsAnalytic : public Analytic {
public:
    PortfolioDetailsAnalytic(const QuantLib::ext::shared_ptr<InputParameters>& inputs,
                             const QuantLib::ext::weak_ptr<ore::analytics::AnalyticsManager>& analyticsManager)
        : Analytic(std::make_unique<PortfolioDetailsAnalyticImpl>(inputs), {}, inputs, analyticsManager) {}

    bool requiresMarketData() const override { return false; }
};

} // namespace analytics
} // namespace ore

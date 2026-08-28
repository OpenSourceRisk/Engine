/*
 Copyright (C) 2022 Quaternion Risk Management Ltd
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

/*! \file orea/app/analytics/pricinganalytic.hpp
    \brief Pricing Analytic
*/

#pragma once

#include <orea/app/analytic.hpp>
#include <orea/app/inputvariables.hpp>
#include <orea/engine/parsensitivityanalysis.hpp>

namespace ore {
namespace analytics {

class InputParameters;

 struct PricingVariables : public InputVariables {
    void loadVariablesImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs) override;

    bool outputCurves_ = false;
    std::string curvesMarketConfig_ = Market::defaultConfiguration;
    std::string curvesGrid_ = "240,1M";
    std::string curvesCalendar_ = "TARGET";
    bool computeTheta_ = false;
    QuantLib::Period thetaPeriod_ = 1 * QuantLib::Days;
};

/*! Pricing-type analytics
  \todo align pillars for par sensitivity analysis
*/
class PricingAnalyticImpl : public Analytic::Impl {
public:
    static constexpr const char* LABEL = "PRICING";

    PricingAnalyticImpl(const QuantLib::ext::shared_ptr<InputParameters>& inputs) : Analytic::Impl(inputs, QuantLib::ext::make_shared<PricingVariables>()) { setLabel(LABEL); }
    void runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader, 
        const std::set<std::string>& runTypes = {}) override;

    void setUpConfigurations() override;
    void releaseMemory() override;
    const QuantLib::ext::shared_ptr<SensitivityAnalysis>& sensiAnalysis() { return sensiAnalysis_; }
    const QuantLib::ext::shared_ptr<ParSensitivityAnalysis>& parAnalysis() { return parAnalysis_; }

    void overwriteResultCurrency(const std::string& ccy);

private:
    QuantLib::ext::shared_ptr<SensitivityAnalysis> sensiAnalysis_;
    QuantLib::ext::shared_ptr<ParSensitivityAnalysis> parAnalysis_;
    bool bermudanClonesWereAdded_ = false;

protected:
    std::optional<std::string> overwriteResultCurrency_;
};

static const std::set<std::string> pricingAnalyticSubAnalytics {"NPV", "CURVES", "CASHFLOW", "CASHFLOWNPV", "SENSITIVITY"};

class PricingAnalytic : public Analytic {
public:
    PricingAnalytic(const QuantLib::ext::shared_ptr<InputParameters>& inputs,
                    const QuantLib::ext::weak_ptr<ore::analytics::AnalyticsManager>& analyticsManager)
        : Analytic(std::make_unique<PricingAnalyticImpl>(inputs), pricingAnalyticSubAnalytics, inputs,
                   analyticsManager) {}
};
 
} // namespace analytics
} // namespace ore

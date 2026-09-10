/*
 Copyright (C) 2023 Quaternion Risk Management Ltd
 All rights reserved.
*/

/*! \file orea/app/analytics/frtbanalytic.hpp
    \brief ORE FRTB Analytic
*/
#pragma once

#include <orea/app/analytic.hpp>
#include <orea/app/inputvariables.hpp>
//#include <oreap/app/analytics/frtbcrifanalytic.hpp>

namespace ore {
namespace analytics {

struct FrtbVariables : public ore::analytics::InputVariables {
    void loadVariablesImpl(const QuantLib::ext::shared_ptr<ore::analytics::InputParameters>& inputs) override;
};

class FrtbAnalyticImpl : public Analytic::Impl {
public:
    static constexpr const char* LABEL = "FRTB";
    static constexpr const char* crifLookupKey = "FRTBCRIF";

    FrtbAnalyticImpl(const QuantLib::ext::shared_ptr<ore::analytics::InputParameters>& inputs)
        : Analytic::Impl(inputs, QuantLib::ext::make_shared<FrtbVariables>()) {
        setLabel(LABEL);
    }
    void runAnalytic(const QuantLib::ext::shared_ptr<ore::data::InMemoryLoader>& loader,
                             const std::set<std::string>& runTypes = {}) override;
    void setUpConfigurations() override;
    void buildDependencies() override;
};

class FrtbAnalytic : public Analytic {
public:
    FrtbAnalytic(const QuantLib::ext::shared_ptr<ore::analytics::InputParameters>& inputs,
                 const QuantLib::ext::weak_ptr<ore::analytics::AnalyticsManager>& analyticsManager);
};

} // namespace analytics
} // namespace oreplus

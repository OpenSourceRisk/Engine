/*
 Copyright (C) 2026 AcadiaSoft, Inc.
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

/*! \file model/fxhestondata.hpp
    \brief FX component data for the cross asset model
    \ingroup models
*/

#pragma once

#include <ored/model/fxdata.hpp>

namespace ore {
namespace data {
using namespace QuantLib;

//! FX Model Parameters
/*! Specification for a FX model heston vol component in the cross asset model.
    \ingroup models */
class FxHestonData : public FxData {
public:
    FxHestonData() : FxData({}, {}, "Heston") {}
    FxHestonData(std::string foreignCcy, std::string domesticCcy, std::string calibrationMoneyness,
                 std::string calibrationGrid, std::string calibrationMethod, std::string initialValues,
                 std::string fixedValues, const std::size_t genericMcEngineSamples = 8192,
                 const std::size_t genericMcEngineTimeStepsPerYear = 24)
        : FxData(foreignCcy, domesticCcy, "Heston", genericMcEngineSamples, genericMcEngineTimeStepsPerYear),
          calibrationMoneyness_(calibrationMoneyness), calibrationGrid_(calibrationGrid),
          calibrationMethod_(calibrationMethod), initialValues_(initialValues), fixedValues_(fixedValues) {}

    //! \name Setters/Getters
    //@{
    const std::string& calibrationMoneyness() const { return calibrationMoneyness_; }
    const std::string& calibrationGrid() const { return calibrationGrid_; }
    const std::string& calibrationMethod() const { return calibrationMethod_; }
    const std::string& initialValues() const { return initialValues_; }
    const std::string& fixedValues() const { return fixedValues_; }
    //@}

    //! \name Serialisation
    //@{
    void fromXML(XMLNode* node) override;
    XMLNode* toXML(XMLDocument& doc) const override;
    //@}

    bool operator==(const FxHestonData& rhs) const = default;
    bool operator!=(const FxHestonData& rhs) const = default;

    QuantLib::ext::shared_ptr<FxData> clone(std::string foreignCcy) const override;

private:
    std::string calibrationMoneyness_;
    std::string calibrationGrid_;
    std::string calibrationMethod_;
    std::string initialValues_;
    std::string fixedValues_;
};

} // namespace data
} // namespace ore

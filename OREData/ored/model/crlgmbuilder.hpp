/*
 Copyright (C) 2016 Quaternion Risk Management Ltd.
 Copyright (C) 2026 AcadiaSoft Inc.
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

#pragma once

#include <map>
#include <ostream>
#include <vector>

#include <ored/model/crlgmdata.hpp>
#include <qle/models/crlgm1fparametrization.hpp>
#include <qle/models/marketobserver.hpp>
#include <qle/models/modelbuilder.hpp>
#include <qle/termstructures/creditvolcurve.hpp>

namespace ore {
using namespace data;
namespace data {
using namespace QuantLib;

//! Builder for a CR-LGM 1f model component
/*! Builds the CrLgm1f parametrization and, when calibration is requested, a basket of CDS
    options. The actual calibration runs in CrossAssetModelBuilder against the assembled
    CrossAssetModel (mirrors the FxBsBuilder / INF-DK pattern). */
class CrLgmBuilder : public QuantExt::ModelBuilder {
public:
    /*! the configuration should refer to the calibration configuration here, alternative
        discounting curves are then usually set in the pricing engines. */
    CrLgmBuilder(const QuantLib::ext::shared_ptr<ore::data::Market>& market,
                 const QuantLib::ext::shared_ptr<CrLgmData>& data,
                 const std::string& configuration = Market::defaultConfiguration,
                 const std::string& referenceCalibrationGrid = "", const std::string& id = "unknown");

    //! \name Inspectors
    //@{
    QuantLib::ext::shared_ptr<QuantExt::CrLgm1fParametrization> parametrization() const;
    std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> optionBasket() const;
    Real error() const;
    //@}

    //! \name ModelBuilder interface
    //@{
    void forceRecalculate() override;
    bool requiresRecalibration() const override;
    //@}

    void setCalibrationDone() const;

private:
    void performCalculations() const override;
    void initParametrization() const;
    void buildOptionBasket() const;
    bool volSurfaceChanged(const bool updateCache) const;
    Date optionExpiry(const Size j) const;
    Period optionTerm(const Size j) const;

    // input data
    QuantLib::ext::shared_ptr<ore::data::Market> market_;
    const std::string configuration_;
    QuantLib::ext::shared_ptr<CrLgmData> data_;
    const std::string referenceCalibrationGrid_;
    const std::string id_;
    std::string name_;

    // computed
    mutable Real error_;
    mutable QuantLib::ext::shared_ptr<QuantExt::CrLgm1fParametrization> parametrization_;
    mutable std::vector<bool> optionActive_;
    mutable std::vector<QuantLib::ext::shared_ptr<BlackCalibrationHelper>> optionBasket_;
    mutable Array optionExpiries_;

    // relevant market data
    Handle<DefaultProbabilityTermStructure> defaultCurve_;
    RelinkableHandle<DefaultProbabilityTermStructure> modelDefaultCurve_;
    Handle<Quote> recovery_;
    Handle<YieldTermStructure> discountCurve_;
    mutable Handle<QuantExt::CreditVolCurve> cdsVol_;

    // cache the cds option volatilities
    mutable std::vector<QuantLib::Real> volCache_;

    // helper flag to process forceRecalculate()
    bool forceCalibration_ = false;

    mutable Date referenceDate_;
    mutable Date parametrizationInitializedOnAnchorDate_;

    // market observer
    QuantLib::ext::shared_ptr<QuantExt::MarketObserver> marketObserver_;
};

} // namespace data
} // namespace ore

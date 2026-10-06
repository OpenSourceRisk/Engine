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

/*! \file scenario/simplescenario.hpp
    \brief Simple scenario class
    \ingroup scenario
*/

#pragma once

#include <orea/scenario/scenario.hpp>
#include <set>

namespace ore {
namespace analytics {

using std::string;

/*! Simple Scenario class
    \ingroup scenario */
class SimpleScenario : public Scenario {
public:
    struct SharedData {
        std::vector<RiskFactorKey> keys;
        std::map<RiskFactorKey, std::size_t> keyIndex;
        std::map<std::pair<RiskFactorKey::KeyType, std::string>, std::vector<std::vector<QuantLib::Real>>> coordinates;
        std::size_t keysHash = 0;
        void refreshKeysHash();
    };

    SimpleScenario() {}
    //! if sharedData is not provided, the instance will create its own shared data block
    SimpleScenario(QuantLib::Date asof, const std::string& label = std::string(), QuantLib::Real numeraireRatio = 1.0,
                   QuantLib::Real logdqdp = 0.0, const QuantLib::ext::shared_ptr<SharedData>& sharedData = nullptr);

    const QuantLib::Date& asof() const override { return asof_; }
    void setAsof(const QuantLib::Date& d) override { asof_ = d; }

    const std::string& label() const override { return label_; }
    void label(const string& s) override { label_ = s; }

    QuantLib::Real getNumeraireRatio() const override { return numeraireRatio_; }
    void setNumeraireRatio(QuantLib::Real n) override { numeraireRatio_ = n; }
    QuantLib::Real getLogdqdp() const override { return logdqdp_; }
    void setLogdqdp(QuantLib::Real v) override { logdqdp_ = v; }

    const bool isAbsolute() const override { return isAbsolute_; }
    const bool isPar() const override { return isPar_; }
    const std::map<std::pair<RiskFactorKey::KeyType, std::string>, std::vector<std::vector<QuantLib::Real>>>&
    coordinates() const override {
        return sharedData_->coordinates;
    }

    std::size_t keysHash() const override { return sharedData_->keysHash; }

    bool has(const RiskFactorKey& key) const override;
    const std::vector<RiskFactorKey>& keys() const override { return sharedData_->keys; }
    void add(const RiskFactorKey& key, QuantLib::Real value) override;
    QuantLib::Real get(const RiskFactorKey& key) const override;

    QuantLib::Size getIndex(const RiskFactorKey& key) const override;
    QuantLib::Real get(const QuantLib::Size index) const override;
    void add(const QuantLib::Size index, QuantLib::Real value) override;

    //! This does _not_ clone the shared data
    QuantLib::ext::shared_ptr<Scenario> clone() const override;

    void setAbsolute(const bool isAbsolute) override;
    void setPar(const bool isPar) override { isPar_ = isPar; };
    void setCoordinates(const RiskFactorKey::KeyType type, const std::string& name,
                        const std::vector<std::vector<QuantLib::Real>>& coordinates);

    //! get shared data block (for construction of sister scenarios)
    const QuantLib::ext::shared_ptr<SharedData>& sharedData() const { return sharedData_; }

    //! get data, order is the same as in keys()
    const std::vector<QuantLib::Real>& data() const { return data_; }

    bool isPar(RiskFactorKey::KeyType rfType, const std::string& rfName) const override;
    void setPar(RiskFactorKey::KeyType rfType, const std::string& rfName, bool isPar = true) override;

private:
    QuantLib::ext::shared_ptr<SharedData> sharedData_;
    bool isAbsolute_ = true;
    bool isPar_ = false;
    QuantLib::Date asof_;
    std::string label_;
    QuantLib::Real numeraireRatio_ = 1.0;
    QuantLib::Real logdqdp_ = 0.0;
    std::vector<QuantLib::Real> data_;

    // parOverrides_ contains `RiskFactorKey(keytype, name, 0)` if and only if that risk factor structure has the 
    // opposite par/non-par interpretation to the scenario-wide default. For example, if isPar_ is false, and we have
    // par rates for USD discount curve then parOverrides_ should contain `{ DiscountCurve, "USD", 0 }`.
    std::set<RiskFactorKey> parOverrides_;
};

} // namespace analytics
} // namespace ore

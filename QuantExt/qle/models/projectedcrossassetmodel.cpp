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

#include <qle/models/projectedcrossassetmodel.hpp>

namespace QuantExt {

QuantLib::ext::shared_ptr<CrossAssetModel>
getProjectedCrossAssetModel(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
                            const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents,
                            std::vector<Size>& projectedStateProcessIndices) {

    projectedStateProcessIndices.clear();

    std::vector<QuantLib::ext::shared_ptr<Parametrization>> parametrizations;

    for (auto const& c : selectedComponents) {
        parametrizations.push_back(model->parametrizations().at(model->idx(c.first, c.second)));
        for (Size p = 0; p < model->stateVariables(c.first, c.second); ++p)
            projectedStateProcessIndices.push_back(model->pIdx(c.first, c.second, p));
    }

    return QuantLib::ext::make_shared<CrossAssetModel>(
        parametrizations, getProjectedCrossAssetModelCorrelations(model, selectedComponents),
        model->salvagingAlgorithm(), model->measure(), model->discretization(),
        unwrapPiecewiseIntegrator(model->integrator()), model->piecewiseIntegrationWrapper(),
        getProjectedCrossAssetModelMarketPriceOfRisk(model, selectedComponents));
}

namespace {
std::vector<Size> getRfIndices(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
                               const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents) {
    std::vector<Size> indices;
    for (auto const& c : selectedComponents) {
        for (Size b = 0; b < model->brownians(c.first, c.second); ++b)
            indices.push_back(model->cIdx(c.first, c.second, b));
    }
    return indices;
}
} // namespace

Matrix getProjectedCrossAssetModelCorrelations(
    const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
    const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents) {
    std::vector<Size> correlationIndices = getRfIndices(model, selectedComponents);
    Matrix correlation(correlationIndices.size(), correlationIndices.size());
    for (Size j = 0; j < correlationIndices.size(); ++j) {
        correlation(j, j) = 1.0;
        for (Size k = 0; k < j; ++k) {
            correlation(k, j) = correlation(j, k) =
                model->correlation()(correlationIndices.at(j), correlationIndices.at(k));
        }
    }
    return correlation;
}

Array getProjectedCrossAssetModelMarketPriceOfRisk(
    const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
    const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents) {
    std::vector<Size> rfIndices = getRfIndices(model, selectedComponents);
    Array mpr(rfIndices.size());
    for (Size j = 0; j < rfIndices.size(); ++j) {
        mpr[j] = model->marketPriceOfRisk()[rfIndices.at(j)];
    }
    return mpr;
}

} // namespace QuantExt

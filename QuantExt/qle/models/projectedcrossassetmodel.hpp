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

/*! \file models/projectedcrossassetmodel.hpp
    \brief cross asset model projection utils
    \ingroup crossassetmodel
*/

#pragma once

#include <qle/models/crossassetmodel.hpp>

namespace QuantExt {

/* Input is a "big" model from which we select components to build a "small" model.
   The projectedStateProcessIndices vector size is the number of state variables of the small model and maps
   a state process component index of the small model to the corresponding index of the big model. */
QuantLib::ext::shared_ptr<CrossAssetModel>
getProjectedCrossAssetModel(const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
                            const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents,
                            std::vector<Size>& projectedStateProcessIndices);

/* Same as above, but calculates and returns the projected model's correlation matrix only */
Matrix getProjectedCrossAssetModelCorrelations(
    const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
    const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents);

/* Same as above, but calculates and returns the projected model's market price of risk only */
Array getProjectedCrossAssetModelMarketPriceOfRisk(
    const QuantLib::ext::shared_ptr<CrossAssetModel>& model,
    const std::set<std::pair<CrossAssetModel::AssetType, Size>>& selectedComponents);

} // namespace QuantExt

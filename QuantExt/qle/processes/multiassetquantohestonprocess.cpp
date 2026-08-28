/*
 Copyright (C) 2025 Quaternion Risk Management Ltd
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

#include <qle/processes/multiassetquantohestonprocess.hpp>

#include <ql/math/array.hpp>
#include <ql/math/matrixutilities/pseudosqrt.hpp>
#include <ql/processes/eulerdiscretization.hpp>
#include <ql/quotes/simplequote.hpp>

#include <iostream>

using namespace QuantLib;

namespace QuantExt {

MultiAssetQuantoHestonProcess::MultiAssetQuantoHestonProcess(
    const std::vector<QuantLib::ext::shared_ptr<HestonProcess>>& processes, const std::vector<Size>& fxProcessIndices,
    const Matrix& spotCorrelation)
    : processes_(processes), fxProcessIndices_(fxProcessIndices), spotCorrelation_(spotCorrelation), isPTD_(false),
      size_(2 * processes.size()), models_(processes.size()), initialValues_(size_, 0.0), segments_(1) {

    QL_REQUIRE(processes.size() > 0, "empty processes vector in MultiAssetQuantoHestonProcess");
    QL_REQUIRE(processes.size() == fxProcessIndices.size(), "vector size mismatch in MultiAssetQuantoHestonProcess");
    QL_REQUIRE(processes.size() == spotCorrelation.rows(), "matrix size mismatch in MultiAssetQuantoHestonProcess");

    for (Size i = 0; i < processes_.size(); ++i) {
        initialValues_[2 * i] = processes_[i]->initialValues()[0];
        initialValues_[2 * i + 1] = processes_[i]->initialValues()[1];
    }

    // build the sqrt of the spot correlation matrix

    buildSqrtSpotCorrelation();

    // populate correction matrices

    correctionMatrices_.resize(processes.size());
    for (Size i = 0; i < processes_.size(); ++i) {
        Real r = processes_[i]->rho();
        correctionMatrices_[i] = correctionMatrix(r, processes_[i]->discretization());
    }
}

MultiAssetQuantoHestonProcess::MultiAssetQuantoHestonProcess(
    const std::vector<QuantLib::ext::shared_ptr<PiecewiseTimeDependentHestonProcess>>& processes,
    const std::vector<Size>& fxProcessIndices, const Matrix& spotCorrelation)
    : ptdProcesses_(processes), fxProcessIndices_(fxProcessIndices), spotCorrelation_(spotCorrelation), isPTD_(true),
      size_(2 * processes.size()), models_(processes.size()), initialValues_(size_, 0.0) {

    QL_REQUIRE(processes.size() > 0, "MultiAssetQuantoHestonProcess called with empty processes vector");
    QL_REQUIRE(processes.size() == fxProcessIndices.size(), "vector size mismatch in MultiAssetQuantoHestonProcess");
    QL_REQUIRE(processes.size() == spotCorrelation.rows(), "matrix size mismatch in MultiAssetQuantoHestonProcess");

    grid_ = ptdProcesses_.front()->model()->timeGrid();
    QL_REQUIRE(grid_.size() > 1, "MultiAssetQuantoHestonProcess expects at least two time grid point");
    for (auto p : ptdProcesses_) {
        QL_REQUIRE(grid_.size() == p->model()->timeGrid().size(),
                   "time grid sizes do not match in MultiAssetQuantoHestonProcess ctor");
        for (Size k = 1; k < grid_.size(); ++k) {
            QL_REQUIRE(close_enough(grid_[k], p->model()->timeGrid()[k]),
                       "time grids do not match in MultiAssetQuantoHestonProcess ctor");
        }
    }
    // Recall that the grid starts with t = 0, so we need to cover grid_.size() - 1 segments
    segments_ = grid_.size() - 1;

    for (Size i = 0; i < ptdProcesses_.size(); ++i) {
        initialValues_[2 * i] = ptdProcesses_[i]->initialValues()[0];
        initialValues_[2 * i + 1] = ptdProcesses_[i]->initialValues()[1];
    }

    // build the sqrt of the spot correlation matrix

    buildSqrtSpotCorrelation();

    // populate the correction matrices

    ptdCorrectionMatrices_.resize(segments_, std::vector<Matrix>(models_));

    for (Size k = 0; k < segments_; ++k) {
        // Like the AnalyticPTDHestonEngine we set t to the segment's mid point, to stay away from jump dates
        Real t = 0.5 * (grid_[k + 1] + grid_[k]);
        for (Size i = 0; i < ptdProcesses_.size(); ++i) {
            Real r = ptdProcesses_[i]->model()->rho(t);
            ptdCorrectionMatrices_[k][i] = correctionMatrix(r, ptdProcesses_[i]->discretization());
        }
    }
}

void MultiAssetQuantoHestonProcess::buildSqrtSpotCorrelation() {
    Matrix tmp(size(), size(), 0.0);
    for (Size k = 0; k < size(); ++k)
        tmp(k, k) = 1.0;
    for (Size i = 0; i < size() / 2; ++i) {
        for (Size j = 0; j < size() / 2; ++j) {
            tmp(2 * i, 2 * j) = spotCorrelation_(i, j);
        }
    }
    sqrtSpotCorrelation_ = pseudoSqrt(tmp, SalvagingAlgorithm::Spectral);
}

Matrix MultiAssetQuantoHestonProcess::correctionMatrix(const Real& r,
                                                       const HestonProcess::Discretization& discretization) const {
    if (discretization == HestonProcess::FullTruncation || discretization == HestonProcess::PartialTruncation ||
        discretization == HestonProcess::Reflection) {
        // QuantLib uses lower triangular decomposition, QL, no correction necessary
        return {{1.0, 0.0}, {0.0, 1.0}};
    } else {
        // QuantLib uses upper triangular decomposition, QU, correction is necessary
        return {{std::sqrt(1.0 - r * r), -r}, {r, std::sqrt(1.0 - r * r)}};
    }
}

Size MultiAssetQuantoHestonProcess::size() const { return size_; }

Size MultiAssetQuantoHestonProcess::factors() const { return size_; }

Array MultiAssetQuantoHestonProcess::initialValues() const { return initialValues_; }

Matrix MultiAssetQuantoHestonProcess::diffusion(Time t, const Array& x) const {
    QL_FAIL("QuantoHestonProcess::diffusion not implemented");
    Matrix m(size_, size_, 0.0);
    return m;
}

Array MultiAssetQuantoHestonProcess::drift(Time t, const Array& x) const {
    QL_FAIL("MultiAssetQuantoHestonProcess::drift not implemented");
    Array drift(size_, 0.0);
    return drift;
}

Array MultiAssetQuantoHestonProcess::apply(const Array& x0, const Array& dx) const {
    Array ret(size_, 0.0);
    for (Size i = 0; i < models_; ++i) {
        ret[2 * i] = x0[2 * i] * std::exp(dx[2 * i]);
        ret[2 * i + 1] = x0[2 * i] + dx[2 * i + 1];
    }
    return ret;
}

Array MultiAssetQuantoHestonProcess::driftAdjustment(Time t, const Array& x) const {
    Array adjustment(size(), 0.0);
    for (Size i = 0; i < models_; ++i) {
        if (fxProcessIndices_[i] == Null<Size>())
            continue;
        Size j = fxProcessIndices_[i];
        auto fxProcess = processes_[j];
        auto eqProcess = processes_[i];
        const Real eqVol = (x[2 * i + 1] > 0.0) ? std::sqrt(x[2 * i + 1])
                           : (eqProcess->discretization() == HestonProcess::Reflection)
                               ? Real(-std::sqrt(-x[2 * i + 1]))
                               : 0.0;
        const Real fxVol = (x[2 * j + 1] > 0.0) ? std::sqrt(x[2 * j + 1])
                           : (fxProcess->discretization() == HestonProcess::Reflection)
                               ? Real(-std::sqrt(-x[2 * j + 1]))
                               : 0.0;
        adjustment[2 * i] = -spotCorrelation_[i][j] * fxVol * eqVol;
        adjustment[2 * i + 1] = -spotCorrelation_[i][j] * eqProcess->rho() * eqProcess->sigma() * fxVol * eqVol;
    }
    return adjustment;
}

Array MultiAssetQuantoHestonProcess::ptdDriftAdjustment(Time tm, const Array& x) const {
    Array adjustment(size(), 0.0);
    for (Size i = 0; i < models_; ++i) {
        if (fxProcessIndices_[i] == Null<Size>())
            continue;
        Size j = fxProcessIndices_[i];
        auto fxProcess = ptdProcesses_[j];
        auto eqProcess = ptdProcesses_[i];
        const Real eqVol = (x[2 * i + 1] > 0.0) ? std::sqrt(x[2 * i + 1])
                           : (eqProcess->discretization() == HestonProcess::Reflection)
                               ? Real(-std::sqrt(-x[2 * i + 1]))
                               : 0.0;
        const Real fxVol = (x[2 * j + 1] > 0.0) ? std::sqrt(x[2 * j + 1])
                           : (fxProcess->discretization() == HestonProcess::Reflection)
                               ? Real(-std::sqrt(-x[2 * j + 1]))
                               : 0.0;
        adjustment[2 * i] = -spotCorrelation_[i][j] * fxVol * eqVol;
        adjustment[2 * i + 1] =
            -spotCorrelation_[i][j] * eqProcess->model()->rho(tm) * eqProcess->model()->sigma(tm) * fxVol * eqVol;
    }
    return adjustment;
}

Size MultiAssetQuantoHestonProcess::locate(Time t) const {
    QL_REQUIRE(t <= grid_.back() && t >= grid_.front(), "time t " << t << " out of range [" << grid_.front() << ", "
                                                                  << grid_.back()
                                                                  << " in MultiAssetQuantoHestonProcess::locate");
    // Locate the segment that contains time t: idx is the index of the closest grid point larger than t
    // We add QL_EPSILON here to ensure that t=0 is within the first segment
    Size idx = std::lower_bound(grid_.begin(), grid_.end(), t + QL_EPSILON) - grid_.begin();
    QL_REQUIRE(idx >= 1 && idx < grid_.size(),
               "next index " << idx << " out of range in MultiAssetQuantoHestonProcess::locate for t=" << t);
    return idx;
}

Array MultiAssetQuantoHestonProcess::evolve(Time t0, const Array& x0, Time dt, const Array& dw) const {

    // Index of the closest grid point larger than t
    Size idx = isPTD_ ? locate(t0) : 1;
    // k0 is the index for picking up the correction matrices relevant for this segment
    Size k0 = idx - 1;
    // mid point of the segment that contains t0 (for the piecewise case)
    Real tm = t0;
    if (isPTD_) {
        Real t1 = grid_[idx - 1];
        Real t2 = grid_[idx];
        tm = 0.5 * (t1 + t2);
    }

    Array a = isPTD_ ? ptdDriftAdjustment(tm, x0) : driftAdjustment(t0, x0);

    // correlate Brownians using input spot correlation

    Array dz = sqrtSpotCorrelation_ * dw;

    // evolve processes and combine results

    Array evolution(size());

    Array x0_heston(2, 0.0);
    Array dW_heston(2, 0.0);
    Array hestonEvolution(2, 0.0);

    for (Size i = 0; i < models_; ++i) {
        // split state into 2d states of individual Heston processes
        x0_heston[0] = x0[2 * i];
        x0_heston[1] = x0[2 * i + 1];

        // split correlated dw's into 2d dz's per Heston process
        dW_heston[0] = dz[2 * i];
        dW_heston[1] = dz[2 * i + 1];

        // apply correction dependent on discretization
        dW_heston = (isPTD_ ? ptdCorrectionMatrices_[k0][i] : correctionMatrices_[i]) * dW_heston;

        // QuantLib Heston evolution
        hestonEvolution = isPTD_ ? ptdProcesses_[i]->evolve(t0, x0_heston, dt, dW_heston)
                                 : processes_[i]->evolve(t0, x0_heston, dt, dW_heston);

        // Combine evolutions and add adjustments to the equity system
        evolution[2 * i] = hestonEvolution[0] * std::exp(a[2 * i] * dt);
        evolution[2 * i + 1] = hestonEvolution[1] + a[2 * i + 1] * dt;

        // Ensure that quanto-adjusted variance processes remain non-negative when using QE etc
        HestonProcess::Discretization discretization =
            isPTD_ ? ptdProcesses_[i]->discretization() : processes_[i]->discretization();
        if (evolution[2 * i + 1] < 0 && discretization != HestonProcess::Reflection &&
            discretization != HestonProcess::FullTruncation && discretization != HestonProcess::PartialTruncation) {
            evolution[2 * i + 1] = 0.0;
        }
    }

    return evolution;
}

} // namespace QuantExt

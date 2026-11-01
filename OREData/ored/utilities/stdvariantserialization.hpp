/*
 Copyright (C) 2026 AcadiaSoft, Inc.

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

/*! \file ored/utilities/stdvariantserialization.hpp
    \brief support for std::variant serialization with boost serialization
*/

#pragma once

#include <boost/version.hpp>

#if BOOST_VERSION >= 108400
#include <boost/serialization/std_variant.hpp>
#else
#include <ored/utilities/stdvariantserializationfallback.hpp>
#endif

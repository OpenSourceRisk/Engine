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

/*! \file qle/python_integration/pythonfunctions.hpp
    \brief interface to external python functions
*/

#pragma once

#include <ql/patterns/singleton.hpp>
#include <map>
#include <string>
#include <vector>

#ifdef ORE_PYTHON_INTEGRATION

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#endif

namespace QuantLib {
class Date;
}

namespace QuantExt {

struct ScriptedTradeMarketData;

class PythonFunctions : public QuantLib::Singleton<PythonFunctions> {
public:
    PythonFunctions();
    ~PythonFunctions();

    // for external calculation of conditional expectatations
    RandomVariable conditionalExpectation(const RandomVariable& r, const std::vector<const RandomVariable*>& regressor,
                                          const Filter& filter = Filter());

    // for external pricing of scripted trades, e.g. using neural networks
    void setScriptedTradeData(const std::string& id,
                              const std::map<std::string, std::vector<std::string>>& initialContext);
    void setScriptedTradeMarketMetaData(const std::string& id, const ScriptedTradeMarketData& marketData);
    Real scriptedTradePricing(const std::string& id, const QuantLib::Date& valuationDate,
                              const ScriptedTradeMarketData& marketData);

private:
    bool initialized_ = false;
#ifdef ORE_PYTHON_INTEGRATION
    void addFunction(PyObject*& f, const std::string& name);
    PyObject* pModule_;
    PyObject* pConditionalExpectation_;
    PyObject* pSetScriptedTradeData_;
    PyObject* pSetScriptedTradeMarketMetaData_;
    PyObject* pScriptedTradePricing_;
#endif


};

} // namespace QuantExt

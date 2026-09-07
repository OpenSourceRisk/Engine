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

#include <qle/math/randomvariable.hpp>
#include <qle/models/scriptedtrademarketdata.hpp>
#include <qle/python_integration/pythonfunctions.hpp>

#include <ql/errors.hpp>
#include <ql/time/date.hpp>

#include <iostream>

using namespace QuantLib;

namespace QuantExt {

#ifdef ORE_PYTHON_INTEGRATION

PyObject* toPythonList(const std::vector<const RandomVariable*>& x) {
    PyObject* x0 = PyList_New(x.front()->size());
    for (std::size_t k = 0; k < x.front()->size(); ++k) {
        PyObject* x1 = PyList_New(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) {
            PyObject* d = PyFloat_FromDouble(x[i]->operator[](k));
            PyList_SET_ITEM(x1, i, d);
        }
        PyList_SET_ITEM(x0, k, x1);
    }
    return x0;
}

PythonFunctions::PythonFunctions() {

    Py_Initialize();

    PyObject* pName = PyUnicode_DecodeFSDefault("ore_python_integration");
    pModule_ = PyImport_Import(pName);
    Py_XDECREF(pName);

    if (pModule_ == nullptr) {
        std::cerr << "error initializing ore_python_integration:" << std::endl;
        if (PyErr_Occurred())
            PyErr_Print();
        return;
    }

    addFunction(pConditionalExpectation_, "conditional_expectation");
    addFunction(pSetScriptedTradeData_, "set_scripted_trade_data");
    addFunction(pSetScriptedTradeMarketMetaData_, "set_scripted_trade_market_metadata");
    addFunction(pScriptedTradePricing_, "scripted_trade_pricing");

    initialized_ = true;
}

PythonFunctions::~PythonFunctions() {
    Py_XDECREF(pConditionalExpectation_);
    Py_XDECREF(pSetScriptedTradeData_);
    Py_XDECREF(pSetScriptedTradeMarketMetaData_);
    Py_XDECREF(pScriptedTradePricing_);
    Py_XDECREF(pModule_);
    if (Py_FinalizeEx() < 0) {
        std::cerr << "PythonFunctions: error in destructor." << std::endl;
    }
}

void PythonFunctions::addFunction(PyObject*& f, const std::string& name) {
    f = PyObject_GetAttrString(pModule_, name.c_str());
    if (f == nullptr || !PyCallable_Check(f)) {
        std::cerr << name << "PythonFunctions: is null or not callable" << std::endl;
        return;
    }
}

namespace {
struct DecRef {
    DecRef(PyObject* p) : p(p) {}
    ~DecRef() { Py_XDECREF(p); }
    PyObject* p;
};
} // namespace

RandomVariable PythonFunctions::conditionalExpectation(const RandomVariable& r,
                                                       const std::vector<const RandomVariable*>& regressor,
                                                       const Filter& filter) {

    QL_REQUIRE(initialized_, "PythonFunctions::conditionalExpectation(): not initialized.");
    QL_REQUIRE(!filter.initialised(), "PythonFunctions::conditionalExpectation() does not support non-empty filter");
    QL_REQUIRE(!regressor.empty(), "PythonFunctions::conditionalExpectation(): empty regressor not allowed.");

    PyObject* xl = toPythonList(regressor);
    PyObject* yl = toPythonList({&r});

    PyObject* pArgs = PyTuple_New(2);
    PyTuple_SetItem(pArgs, 0, xl);
    PyTuple_SetItem(pArgs, 1, yl);

    DecRef decRefpArgs(pArgs);

    PyObject* result = PyObject_CallObject(pConditionalExpectation_, pArgs);

    DecRef decRefResult(result);

    if (PyErr_Occurred()) {
        std::cerr << "PythonFunctions::conditionalExpectation(): an error occured." << std::endl;
        PyErr_Print();
    }

    RandomVariable tmp;

    if (result != nullptr && PyList_Check(result)) {
        std::size_t n = PyList_Size(result);
        tmp = RandomVariable(n);
        for (std::size_t i = 0; i < n; ++i) {
            tmp.set(i, PyFloat_AsDouble(PyList_GET_ITEM(result, i)));
        }
    } else {
        QL_FAIL("PythonFunctions::conditionalExpectation(): no result returned.");
    }

    return tmp;
}

void PythonFunctions::setScriptedTradeData(const std::string& id,
                                           const std::map<std::string, std::vector<std::string>>& initialContext) {

    PyObject* arg_id = PyUnicode_FromString(id.c_str());
    PyObject* arg_dict = PyDict_New();

    for (auto const& [k, v] : initialContext) {
        PyObject* list = PyList_New(v.size());
        Size counter = 0;
        for (auto const& v2 : v) {
            PyList_SetItem(list, counter++, PyUnicode_FromString(v2.c_str()));
        }
        PyObject* key = PyUnicode_FromString(k.c_str());
        PyDict_SetItem(arg_dict, key, list);
        DecRef decRefKey(key);
        DecRef decRefVal(list);
    }

    PyObject* pArgs = PyTuple_New(2);
    PyTuple_SetItem(pArgs, 0, arg_id);
    PyTuple_SetItem(pArgs, 1, arg_dict);

    DecRef decRefpArgs(pArgs);

    PyObject* result = PyObject_CallObject(pSetScriptedTradeData_, pArgs);

    if (PyErr_Occurred()) {
        std::cerr << "PythonFunctions::setScriptedTradeData(): an error occured." << std::endl;
        PyErr_Print();
    }

    DecRef decRefResult(result);

    if (result != nullptr && PyLong_Check(result)) {
        QL_REQUIRE(PyLong_AsLong(result) == 0,
                   "PythonFunctions::setScriptedTradeData(" << id << "): return code " << PyLong_AsLong(result));
    } else {
        QL_FAIL("PythonFunctions::conditionalExpectation(): no result returned.");
    }

    return;
}

void PythonFunctions::setScriptedTradeMarketMetaData(const std::string& id, const ScriptedTradeMarketData& marketData) {

    PyObject* arg_id = PyUnicode_FromString(id.c_str());

    PyObject* arg_curveTimes = PyList_New(marketData.curveTimes.size());
    for (Size i = 0; i < marketData.curveTimes.size(); ++i) {
        PyObject* tmp = PyList_New(marketData.curveTimes[i].size());
        Size counter = 0;
        for (auto const& t : marketData.curveTimes[i])
            PyList_SetItem(tmp, counter++, PyFloat_FromDouble(t));
        PyList_SetItem(arg_curveTimes, i, tmp);
    }

    PyObject* arg_volTimesStrikes = PyList_New(marketData.volTimesStrikes.size());
    for (Size i = 0; i < marketData.volTimesStrikes.size(); ++i) {
        PyObject* tmp = PyList_New(marketData.volTimesStrikes[i].size());
        Size counter = 0;
        for (auto const& p : marketData.volTimesStrikes[i]) {
            PyObject* tmp2 = PyList_New(2);
            PyList_SetItem(tmp2, 0, PyFloat_FromDouble(p.first));
            PyList_SetItem(tmp2, 1, PyFloat_FromDouble(p.second));
            PyList_SetItem(tmp, counter++, tmp2);
        }
        PyList_SetItem(arg_volTimesStrikes, i, tmp);
    }

    PyObject* pArgs = PyTuple_New(3);
    PyTuple_SetItem(pArgs, 0, arg_id);
    PyTuple_SetItem(pArgs, 1, arg_curveTimes);
    PyTuple_SetItem(pArgs, 2, arg_volTimesStrikes);

    DecRef decRefpArgs(pArgs);

    PyObject* result = PyObject_CallObject(pSetScriptedTradeMarketMetaData_, pArgs);

    if (PyErr_Occurred()) {
        std::cerr << "PythonFunctions::setScriptedTradeMarketMetaData(): an error occured." << std::endl;
        PyErr_Print();
    }

    DecRef decRefResult(result);

    if (result != nullptr && PyLong_Check(result)) {
        QL_REQUIRE(PyLong_AsLong(result) == 0, "PythonFunctions::setScriptedTradeMarketMetaData("
                                                   << id << "): return code " << PyLong_AsLong(result));
    } else {
        QL_FAIL("PythonFunctions::setScriptedTradeMarketMetaData(): no result returned.");
    }

    return;
}

Real PythonFunctions::scriptedTradePricing(const std::string& id, const Date& valuationDate,
                                           const ScriptedTradeMarketData& marketData) {

    PyObject* arg_id = PyUnicode_FromString(id.c_str());

    std::ostringstream d;
    d << QuantLib::io::iso_date(valuationDate);
    PyObject* arg_date = PyUnicode_FromString(d.str().c_str());

    PyObject* arg_curveData = PyList_New(marketData.curveTimes.size());
    for (Size i = 0; i < marketData.curveTimes.size(); ++i) {
        PyObject* tmp = PyList_New(marketData.curveTimes[i].size());
        Size counter = 0;
        for (auto const& d : marketData.curveData[i])
            PyList_SetItem(tmp, counter++, PyFloat_FromDouble(d));
        PyList_SetItem(arg_curveData, i, tmp);
    }

    PyObject* arg_volData = PyList_New(marketData.volTimesStrikes.size());
    for (Size i = 0; i < marketData.volTimesStrikes.size(); ++i) {
        PyObject* tmp = PyList_New(marketData.volTimesStrikes[i].size());
        Size counter = 0;
        for (auto const& d : marketData.volData[i])
            PyList_SetItem(tmp, counter++, PyFloat_FromDouble(d));
        PyList_SetItem(arg_volData, i, tmp);
    }

    PyObject* arg_spotData = PyList_New(marketData.spotData.size());
    for (Size i = 0; i < marketData.spotData.size(); ++i) {
        PyList_SetItem(arg_spotData, i, PyFloat_FromDouble(marketData.spotData[i]));
    }

    PyObject* pArgs = PyTuple_New(5);
    PyTuple_SetItem(pArgs, 0, arg_id);
    PyTuple_SetItem(pArgs, 1, arg_date);
    PyTuple_SetItem(pArgs, 2, arg_curveData);
    PyTuple_SetItem(pArgs, 3, arg_volData);
    PyTuple_SetItem(pArgs, 4, arg_spotData);

    DecRef decRefpArgs(pArgs);

    PyObject* result = PyObject_CallObject(pScriptedTradePricing_, pArgs);

    if (PyErr_Occurred()) {
        std::cerr << "PythonFunctions::scriptedTradePricing(): an error occured." << std::endl;
        PyErr_Print();
    }

    DecRef decRefResult(result);

    if (result != nullptr && PyFloat_Check(result)) {
        return PyFloat_AsDouble(result);
    } else {
        QL_FAIL("PythonFunctions::scriptedTradePricing(): no result returned.");
    }
}

#else

PythonFunctions::PythonFunctions() { initialized_ = true; }
PythonFunctions::~PythonFunctions() {}

RandomVariable PythonFunctions::conditionalExpectation(const RandomVariable& r,
                                                       const std::vector<const RandomVariable*>& regressor,
                                                       const Filter& filter) {
    QL_FAIL("PythonFunctions::conditionalExpectation(): not available, compile with ORE_PYTHON_INTEGRATION");
}

void PythonFunctions::setScriptedTradeData(const std::string& id,
                                           const std::map<std::string, std::vector<std::string>>& initialContext) {
    QL_FAIL("PythonFunctions::setScriptedTradeData(): not available, compile with ORE_PYTHON_INTEGRATION");
}

void PythonFunctions::setScriptedTradeMarketMetaData(const std::string& id, const ScriptedTradeMarketData& marketData) {
    QL_FAIL("PythonFunctions::setScriptedTradeMetaData(): not available, compile with ORE_PYTHON_INTEGRATION");
}

Real PythonFunctions::scriptedTradePricing(const std::string& id, const QuantLib::Date& valuationDate,
                                           const ScriptedTradeMarketData& marketData) {
    QL_FAIL("PythonFunctions::scriptedTradePricing(): not available, compile with ORE_PYTHON_INTEGRATION");
}

#endif

} // namespace QuantExt

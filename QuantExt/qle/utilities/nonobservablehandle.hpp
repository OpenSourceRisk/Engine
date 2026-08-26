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

/*! \file qle/utilities/nonobservablehandle.hpp
    \brief a non-observable handle
*/

#pragma once

namespace QuantExt {

template <class T> class NonObservableHandle {
protected:
    class Link {
    public:
        Link(const ext::shared_ptr<T>& h);
        Link(ext::shared_ptr<T>&& h);
        void linkTo(ext::shared_ptr<T>);
        bool empty() const { return !h_; }
        const ext::shared_ptr<T>& currentLink() const { return h_; }

    private:
        ext::shared_ptr<T> h_;
    };
    ext::shared_ptr<Link> link_;

public:
    NonObservableHandle() : NonObservableHandle(ext::shared_ptr<T>()) {}
    explicit NonObservableHandle(const ext::shared_ptr<T>& p) : link_(new Link(p)) {}
    explicit NonObservableHandle(ext::shared_ptr<T>&& p) : link_(new Link(std::move(p))) {}
    const ext::shared_ptr<T>& currentLink() const;
    const ext::shared_ptr<T>& operator->() const;
    const ext::shared_ptr<T>& operator*() const;
    bool empty() const;
    //! equality test
    template <class U> bool operator==(const NonObservableHandle<U>& other) const { return link_ == other.link_; }
    //! disequality test
    template <class U> bool operator!=(const NonObservableHandle<U>& other) const { return link_ != other.link_; }
    //! strict weak ordering
    template <class U> bool operator<(const NonObservableHandle<U>& other) const { return link_ < other.link_; }
};

template <class T> class RelinkableNonObservableHandle : public NonObservableHandle<T> {
public:
    RelinkableNonObservableHandle() : RelinkableNonObservableHandle(ext::shared_ptr<T>()) {}
    explicit RelinkableNonObservableHandle(const ext::shared_ptr<T>& p);
    explicit RelinkableNonObservableHandle(ext::shared_ptr<T>&& p);
    void linkTo(const ext::shared_ptr<T>& h);
    void linkTo(ext::shared_ptr<T>&& h);
    void reset();
};

// inline definitions

template <class T> inline NonObservableHandle<T>::Link::Link(const ext::shared_ptr<T>& h) { linkTo(h); }
template <class T> inline NonObservableHandle<T>::Link::Link(ext::shared_ptr<T>&& h) { linkTo(std::move(h)); }
template <class T> inline void NonObservableHandle<T>::Link::linkTo(ext::shared_ptr<T> h) {
    if (h != h_) {
        h_ = std::move(h);
    }
}

template <class T> inline const ext::shared_ptr<T>& NonObservableHandle<T>::currentLink() const {
    QL_REQUIRE(!empty(), "empty NonObservableHandle cannot be dereferenced");
    return link_->currentLink();
}

template <class T> inline const ext::shared_ptr<T>& NonObservableHandle<T>::operator->() const {
    QL_REQUIRE(!empty(), "empty NonObservableHandle cannot be dereferenced");
    return link_->currentLink();
}

template <class T> inline const ext::shared_ptr<T>& NonObservableHandle<T>::operator*() const {
    QL_REQUIRE(!empty(), "empty NonObservableHandle cannot be dereferenced");
    return link_->currentLink();
}

template <class T> inline bool NonObservableHandle<T>::empty() const { return link_->empty(); }
template <class T>
inline RelinkableNonObservableHandle<T>::RelinkableNonObservableHandle(const ext::shared_ptr<T>& p)
    : NonObservableHandle<T>(p) {}
template <class T>
inline RelinkableNonObservableHandle<T>::RelinkableNonObservableHandle(ext::shared_ptr<T>&& p)
    : NonObservableHandle<T>(std::move(p)) {}
template <class T> inline void RelinkableNonObservableHandle<T>::linkTo(const ext::shared_ptr<T>& h) {
    this->link_->linkTo(h);
}
template <class T> inline void RelinkableNonObservableHandle<T>::linkTo(ext::shared_ptr<T>&& h) {
    this->link_->linkTo(std::move(h));
}
template <class T> inline void RelinkableNonObservableHandle<T>::reset() { this->link_->linkTo(nullptr, true); }

} // namespace QuantExt

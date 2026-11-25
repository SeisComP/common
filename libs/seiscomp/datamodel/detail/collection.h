/***************************************************************************
 * Copyright (C) gempa GmbH                                                *
 * All rights reserved.                                                    *
 * Contact: gempa GmbH (seiscomp-dev@gempa.de)                             *
 *                                                                         *
 * GNU Affero General Public License Usage                                 *
 * This file may be used under the terms of the GNU Affero                 *
 * Public License version 3.0 as published by the Free Software Foundation *
 * and appearing in the file LICENSE included in the packaging of this     *
 * file. Please review the following information to ensure the GNU Affero  *
 * Public License version 3.0 requirements will be met:                    *
 * https://www.gnu.org/licenses/agpl-3.0.html.                             *
 *                                                                         *
 * Other Usage                                                             *
 * Alternatively, this file may be used in accordance with the terms and   *
 * conditions contained in a signed written agreement between you and      *
 * gempa GmbH.                                                             *
 ***************************************************************************/


#ifndef SEISCOMP_DATAMODEL_DETAIL_COLLECTION_H
#define SEISCOMP_DATAMODEL_DETAIL_COLLECTION_H


#include <cstddef>


namespace Seiscomp::DataModel::Detail {


template <typename PARENT, typename CHILD, CHILD *(PARENT::*at)(size_t) const, size_t (PARENT::*fSize)() const>
class ConstCollection {
	public:
		class Iterator {
			public:
				Iterator() = default;
				Iterator(const PARENT *p) : _parent(p) {}
				Iterator(const PARENT *p, size_t index) : _parent(p), _index(index) {}

				constexpr bool operator==(const Iterator &other) const {
					return (_parent == other._parent) && (_index == other._index);
				}

				constexpr bool operator!=(const Iterator &other) const {
					return !(*this == other);
				}

				CHILD *operator*() const {
					return (_parent->*at)(_index);
				}

				void operator++() {
					++_index;
				}

				constexpr size_t index() const {
					return _index;
				}

			private:
				const PARENT *_parent{nullptr};
				size_t        _index{0};
		};

	public:
		ConstCollection(const PARENT *parent = nullptr)
		: _parent(parent) {}

	public:
		constexpr size_t size() const {
			return (_parent->*fSize)();
		}

		Iterator begin() const {
			return {_parent};
		}

		Iterator end() const {
			return {_parent, size()};
		}

	private:
		const PARENT *_parent;
};


}


#endif

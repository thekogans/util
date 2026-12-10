// Copyright 2011 Boris Kogan (boris@thekogans.net)
//
// This file is part of libthekogans_util.
//
// libthekogans_util is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// libthekogans_util is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with libthekogans_util. If not, see <http://www.gnu.org/licenses/>.

#include "thekogans/util/SerializableValues.h"

namespace thekogans {
    namespace util {

        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE (
            thekogans::util::StringValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE (
            thekogans::util::CloneableStringValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::StringArrayValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::CloneableStringArrayValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::AddressArrayValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::CloneableAddressArrayValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::GUIDArrayValue,
            1,
            0,
            Serializable::TYPE)
        THEKOGANS_UTIL_IMPLEMENT_SERIALIZABLE_T (
            thekogans::util::CloneableGUIDArrayValue,
            1,
            0,
            Serializable::TYPE)

    } // namespace util
} // namespace thekogans

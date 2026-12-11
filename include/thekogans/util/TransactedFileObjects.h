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

#if !defined (__thekogans_util_TransactedFileObjects_h)
#define __thekogans_util_TransactedFileObjects_h

#include <string>
#include <vector>
#include "thekogans/util/Config.h"
#include "thekogans/util/GUID.h"
#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/SerializableValues.h"

namespace thekogans {
    namespace util {

        /// \struct StringObject TransactedFileObjects.h thekogans/util/TransactedFileObjects.h
        ///
        /// \brief
        /// Variable size string object.
        struct _LIB_THEKOGANS_UTIL_DECL StringObject :
                public virtual TransactedFile::Object,
                public StringValue {
            /// \brief
            /// StringObject is a \see{TransactedFile::Object}.
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (StringObject)
            /// \brief
            /// StringObject has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (StringObject)

            /// \brief
            /// ctor.
            /// \param[in] value std::string to initialize this value with.
            StringObject (
                const std::string &value = std::string ()) :
                StringValue (value) {}

            void SetValue (const std::string &value_) {
                value = value_;
                SetDirty ();
            }
        };

        /// \struct ArrayObject TransactedFileObjects.h thekogans/util/TransactedFileObjects.h
        ///
        /// \brief
        /// ArrayObject is a template for storing arrays of types.
        template<typename T>
        struct ArrayObject :
                public virtual TransactedFile::Object,
                public ArrayValue<T> {
            /// \brief
            /// StringArrayObject is a \see{TransactedFile::Object}.
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (ArrayObject<T>)
            /// \brief
            /// StringObject has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (ArrayObject<T>)

            /// \brief
            /// ctor.
            /// \param[in] value_ Value to initialize with.
            ArrayObject (
                const std::vector<T> &value = std::vector<T> {}) :
                ArrayValue<T> (value) {}

            void AddValue (const T &value_) {
                this->value.push_back (value_);
                SetDirty ();
            }
        };

        using StringArrayObject = ArrayObject<std::string>;
        using AddressArrayObject = ArrayObject<TransactedFile::Object::Address>;
        using GUIDArrayObject = ArrayObject<GUID>;

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_TransactedFileObjects_h)

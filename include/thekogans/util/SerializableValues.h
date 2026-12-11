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

#if !defined (__thekogans_util_SerializableValues_h)
#define __thekogans_util_SerializableValues_h

#include <string>
#include <vector>
#include "thekogans/util/Config.h"
#include "thekogans/util/GUID.h"
#include "thekogans/util/Serializable.h"
#include "thekogans/util/ToStringConvertible.h"
#include "thekogans/util/Cloneable.h"
#include "thekogans/util/TransactedFile.h"

namespace thekogans {
    namespace util {

        /// \struct StringValue SerializableValues.h thekogans/util/SerializableValues.h
        ///
        /// \brief
        /// Variable size string value.
        struct _LIB_THEKOGANS_UTIL_DECL StringValue :
                public virtual Serializable,
                public virtual ToStringConvertible {
            /// \brief
            /// StringValue is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (StringValue)
            /// \brief
            /// StringKey has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (StringValue)

            /// \brief
            /// The actual string.
            std::string value;

            /// \brief
            /// ctor.
            /// \param[in] value_ std::string to initialize this value with.
            StringValue (const std::string &value_ = std::string ()) :
                value (value_) {}

            // Serializable
            /// \brief
            /// Return the serialized value size.
            /// \return Serialized value size.
            virtual std::size_t Size (Serializer &serializer) noexcept override {
                return Serializer::Size (value);
            }
            /// \brief
            /// Read the value from the given serializer.
            /// \param[in] serializer \see{Serializer} to read the value from.
            virtual void Read (Serializer &serializer) override {
                serializer >> value;
            }
            /// \brief
            /// Write the value to the given serializer.
            /// \param[out] serializer \see{Serializer} to write the value to.
            virtual void Write (Serializer &serializer) override {
                serializer << value;
            }

            virtual std::string ToString () const override {
                return value;
            }
        };

        struct _LIB_THEKOGANS_UTIL_DECL CloneableStringValue :
                public StringValue,
                public virtual Cloneable {
            /// \brief
            /// StringValue is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (CloneableStringValue)
            /// \brief
            /// StringKey has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (CloneableStringValue)

            /// \brief
            /// ctor.
            /// \param[in] value_ std::string to initialize this value with.
            CloneableStringValue (const std::string &value = std::string ()) :
                StringValue (value) {}

            // Cloneable
            virtual Cloneable::SharedPtr Clone () const override {
                return new CloneableStringValue (value);
            }
        };

        /// \struct ArrayValue SerializableValues.h thekogans/util/SerializableValues.h
        ///
        /// \brief
        /// ArrayValue is a template for storing arrays of types.
        template<typename T>
        struct ArrayValue : public virtual Serializable {
            /// \brief
            /// StringArrayValue is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (ArrayValue<T>)
            /// \brief
            /// StringKey has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (ArrayValue<T>)

            /// \brief
            /// The actual array.
            std::vector<T> value;

            /// \brief
            /// ctor.
            /// \param[in] value_ Value to initialize with.
            ArrayValue (const std::vector<T> &value_ = std::vector<T> {}) :
                value (value_) {}

            /// \brief
            /// Return array length.
            /// \return Array length.
            inline std::size_t GetLength () const {
                return value.size ();
            }

            /// \brief
            /// const (rvalue) element accessor.
            /// \param[in] index Element index to return.
            /// \return reference to element at index.
            inline const T &operator [] (std::size_t index) const {
                if (index < value.size ()) {
                    return value[index];
                }
                else {
                    THEKOGANS_UTIL_THROW_ERROR_CODE_EXCEPTION (
                        THEKOGANS_UTIL_OS_ERROR_CODE_EOVERFLOW);
                }
            }
            /// \brief
            /// lvalue element accessor.
            /// \param[in] index Element index to return.
            /// \return Reference to element at index.
            inline T &operator [] (std::size_t index) {
                if (index < value.size ()) {
                    return value[index];
                }
                else {
                    THEKOGANS_UTIL_THROW_ERROR_CODE_EXCEPTION (
                        THEKOGANS_UTIL_OS_ERROR_CODE_EOVERFLOW);
                }
            }

            // Serializable
            /// \brief
            /// Return the serialized value size.
            /// \return Serialized value size.
            virtual std::size_t Size (Serializer &serializer) noexcept override {
                return Serializer::Size (value);
            }
            /// \brief
            /// Read the value from the given serializer.
            /// \param[in] serializer \see{Serializer} to read the value from.
            virtual void Read (Serializer &serializer) override {
                serializer >> value;
            }
            /// \brief
            /// Write the value to the given serializer.
            /// \param[out] serializer \see{Serializer} to write the value to.
            virtual void Write (Serializer &serializer) override {
                serializer << value;
            }
        };

        /// \struct CloneableArrayValue SerializableValues.h thekogans/util/SerializableValues.h
        ///
        /// \brief
        template<typename T>
        struct CloneableArrayValue :
                public ArrayValue<T>,
                public virtual Cloneable {
            /// \brief
            /// CloneableArrayValue is a \see{Serializable}.
            THEKOGANS_UTIL_DECLARE_SERIALIZABLE (CloneableArrayValue<T>)
            /// \brief
            /// CloneableArrayValue has a private heap to help with memory fragmentation.
            THEKOGANS_UTIL_IMPLEMENT_GLOBAL_SLAB_ALLOCATOR_FUNCTIONS (CloneableArrayValue<T>)

            CloneableArrayValue (const std::vector<T> &value = std::vector<T> {}) :
                ArrayValue<T> (value) {}

            // Cloneable
            virtual Cloneable::SharedPtr Clone () const override {
                return new CloneableArrayValue<T> (this->value);
            }
        };

        using StringArrayValue = ArrayValue<std::string>;
        using CloneableStringArrayValue = CloneableArrayValue<std::string>;
        using AddressArrayValue = ArrayValue<TransactedFile::Object::Address>;
        using CloneableAddressArrayValue = CloneableArrayValue<TransactedFile::Object::Address>;
        using GUIDArrayValue = ArrayValue<GUID>;
        using CloneableGUIDArrayValue = CloneableArrayValue<GUID>;

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_SerializableValues_h)

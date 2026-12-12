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

/// \brief
/// Forward declaration of \see{Object} needed by \see{ObjectEvents}.
struct Object;

/// \struct TransactedFile::ObjectEvents TransactedFileObject.h
/// thekogans/util/TransactedFileObject.h
///
/// \brief
/// Subscribe to ObjectEvents to receive notifications about file
/// store lifetime. This is useful when you have containing objects
/// (objects that contain other objects). They can register for their
/// children's events and be notified when containing child offset changed.
struct _LIB_THEKOGANS_UTIL_DECL ObjectEvents {
    /// \brief
    /// dtor.
    virtual ~ObjectEvents () {}

    /// \brief
    /// \see{Object} allocated a block in the file.
    /// \param[in] object \see{Object} whose offset has become valid.
    virtual void OnTransactedFileObjectAllocBlock (
        RefCounted::SharedPtr<Object> /*object*/) noexcept {}
    /// \brief
    /// \see{Object} freed its file block.
    /// \param[in] object \see{Object} whose offset has become invalid.
    /// VERY IMPORTANT SEMANTICS: When you get this notification,
    /// object->GetOffset () will still point to the old offset (which
    /// has been freed).
    virtual void OnTransactedFileObjectFreeBlock (
        RefCounted::SharedPtr<Object> /*object*/) noexcept {}
};

struct ObjectRange;
struct ObjectDepot;

/// \struct TransactedFile::Object TransactedFileObject.h thekogans/util/TransactedFileObject.h
///
/// \brief
/// A TransactedFile Object is an object that has allocated at least one block
/// from \see{TransactedFile::Allocator} and participates in \see{TransactedFileTransactionEvents}.
struct _LIB_THEKOGANS_UTIL_DECL Object :
        public virtual Serializable,
        public Subscriber<TransactedFileTransactionEvents>,
        public Subscriber<TransactedFileStructureEvents>,
        public Producer<ObjectEvents> {
    /// \brief
    /// Object is a \see{util::DynamicCreatable} abstract base.
    THEKOGANS_UTIL_DECLARE_DYNAMIC_CREATABLE_ABSTRACT_BASE (Object)

    static constexpr ui32 MAGIC = 0x4F424A21; // 'OBJ!'

    static_assert (std::is_same_v<OffsetType, ui64>);

    struct Handle {
        static constexpr ui64 GENERATION_SHIFT = 32;
        static constexpr ui64 GENERATION_MASK = THEKOGANS_UTIL_UI64_LITERAL (0x7FFFFFFF);
        static constexpr ui64 INDEX_MASK = THEKOGANS_UTIL_UI64_LITERAL (0xFFFFFFFF);
        static constexpr std::size_t SIZE = UI64_SIZE;

        ui64 value{0};

        constexpr Handle () noexcept = default;
        constexpr explicit Handle (ui64 value_) noexcept :
            value (value_) {}
        constexpr Handle (ui32 index, ui32 generation) noexcept :
            value (((static_cast<ui64> (generation) & GENERATION_MASK) << GENERATION_SHIFT) |
                (static_cast<ui64> (index) & INDEX_MASK)) {}

        constexpr ui32 GetIndex () const noexcept {
            return static_cast<ui32> (value & INDEX_MASK);
        }

        constexpr ui32 GetGeneration () const noexcept {
            return static_cast<ui32> ((value >> GENERATION_SHIFT) & GENERATION_MASK);
        }
        inline void IncGeneration () noexcept {
            value += THEKOGANS_UTIL_UI64_LITERAL (1) << GENERATION_SHIFT;
        }

        constexpr explicit operator bool () const noexcept {
            return GetIndex () != 0;
        }

        constexpr bool operator == (const Handle &other) const noexcept {
            return value == other.value;
        }

        constexpr bool operator != (const Handle &other) const noexcept {
            return value != other.value;
        }
    };
    static_assert (std::atomic<Handle>::is_always_lock_free);

    struct Address {
        static constexpr ui64 HANDLE_MASK = THEKOGANS_UTIL_UI64_LITERAL (1) << 63;
        static constexpr std::size_t SIZE = Handle::SIZE;

        ui64 value{0};

        constexpr Address () noexcept = default;
        constexpr explicit Address (OffsetType offset_) noexcept :
            value (offset_ & ~HANDLE_MASK) {}
        constexpr explicit Address (Handle handle_) noexcept :
            value (handle_.value | HANDLE_MASK) {}

        constexpr std::size_t Size () const noexcept {
            return SIZE;
        }

        inline Address &operator = (ui64 value_) {
            value = value_;
            return *this;
        }

        constexpr bool IsHandle () const noexcept {
            return (value & HANDLE_MASK) != 0;
        }

        constexpr ui64 GetOffset () const noexcept {
            return !IsHandle () ? value : 0;
        }

        constexpr Handle GetHandle () const noexcept {
            return IsHandle () ? Handle (value & ~HANDLE_MASK) : Handle{};
        }

        constexpr ui32 GetIndex () const noexcept {
            return IsHandle () ? GetHandle ().GetIndex () : 0;
        }

        constexpr ui32 GetGeneration () const noexcept {
            return IsHandle () ? GetHandle ().GetGeneration () : 0;
        }

        constexpr explicit operator bool () const noexcept {
            return IsHandle () ? static_cast<bool> (GetHandle ()) : (value != 0);
        }

        constexpr bool operator == (const Address &other) const noexcept {
            return value == other.value;
        }

        constexpr bool operator != (const Address &other) const noexcept {
            return value != other.value;
        }

        void Retain (
                TransactedFile *file,
                Object *object = nullptr,
                Subscriber<ObjectEvents> *subscriber = nullptr) const {
            if (IsHandle ()) {
                file->GetObjectDepot ()->AddObjectReference (GetHandle ());
            }
            else if (object != nullptr && subscriber != nullptr) {
                object->Producer<ObjectEvents>::Subscribe (*subscriber);
            }
        }

        void Release (
                TransactedFile *file,
                Object *object = nullptr,
                Subscriber<ObjectEvents> *subscriber = nullptr) const {
            if (IsHandle ()) {
                file->GetObjectDepot ()->ReleaseObjectReference (GetHandle ());
            }
            else {
                if (object != nullptr && subscriber != nullptr) {
                    object->Producer<ObjectEvents>::Unsubscribe (*subscriber);
                }
                if (object != nullptr) {
                    object->FreeBlock ();
                }
                else if (GetOffset () != 0) {
                    Object::DestroyObject (file, GetOffset ());
                }
            }
        }
    };
    static_assert (sizeof (Address) == Address::SIZE);
    static_assert (std::atomic<Address>::is_always_lock_free);

protected:
    /// \brief
    /// \see{TransactedFile} whose \see{TransactedFileTransactionEvents}
    /// we're participants of.
    TransactedFile *file{nullptr};
    /// \brief
    /// Our address inside the \see{TransactedFile}.
    OffsetType offset{0};
    Handle handle{0, 0};
    std::size_t size{0};
    bool destroyed{false};

    friend struct ObjectRange;
    friend struct ObjectDepot;

public:
    //                         |       init       |
    // -------+----------------+------------------+
    //  file  |   == nullptr   |   != nullptr     |
    // -------+----------------+------------------+
    // offset | zombie state   | brand new object |
    //  == 0  | ctor only.     | set dirty.       |
    // -------+----------------+------------------+
    //        | error state    | a file backed    |
    //  != 0  |                | object, reload.  |
    // -------+----------------+------------------+
    template<typename T, typename... Args>
    static typename T::SharedPtr Create (
            TransactedFile *file,
            OffsetType offset,
            Args&&... args) {
        THEKOGANS_UTIL_ASSERT (file != nullptr,
            "TransactedFile::Object::Create called with nullptr for TransactedFile.");
        typename T::SharedPtr object (new T (std::forward<Args> (args)...));
        object->Init (file, offset);
        return object;
    }

    /// \brief
    /// Type deleter method.
    using DeleterType = std::function<void (TransactedFile */*file*/, OffsetType /*offset*/)>;
    /// \brief
    /// Maps type name to it's deleter method.
    using DeleterMapType = HashedStringMapType<DeleterType>;

    static DeleterMapType &GetDeleters () {
        static DeleterMapType deleters;
        return deleters;
    }

    static void DestroyObject (
        TransactedFile *file,
        OffsetType offset);
    static void FreeObject (
        TransactedFile *file,
        OffsetType offset);

#if defined (THEKOGANS_UTIL_TYPE_Static)
    /// \brief
    static void StaticInit ();
#else // defined (THEKOGANS_UTIL_TYPE_Static)
    /// \struct TransactedFile::Object::DeleterMapInitializer TransactedFileObject.h
    /// thekogans/util/TransactedFileObject.h
    ///
    /// \brief
    struct _LIB_THEKOGANS_UTIL_DECL DeleterMapInitializer {
        /// \brief
        /// ctor.
        /// \param[in] type DynamicCreatable type (it's class name).
        /// \param[in] deleter DynamicCreatable creation factory.
        DeleterMapInitializer (
                const HashedString &type,
                DeleterType deleter) {
            DeleterMapType &deleterMap = GetDeleters ();
            deleterMap[type] = deleter;
        }
    };
#endif // defined (THEKOGANS_UTIL_TYPE_Shared)

    /// \brief
    /// Return the file.
    /// \return file.
    inline TransactedFile *GetFile () const {
        return file;
    }

    /// \brief
    /// Return the offset.
    /// \return offset.
    inline OffsetType GetOffset () const noexcept {
        return offset;
    }
    inline Handle GetHandle () const noexcept {
        return handle;
    }
    inline Address GetAddress () const noexcept {
        return handle ? Address (handle) : Address (offset);
    }

    inline bool IsDestroyed () const noexcept {
        return destroyed;
    }
    void SetDestroyed ();

    virtual bool IsDirty () {
        return file->Producer<TransactedFileTransactionEvents>::IsSubscribed (*this);
    }
    /// \brief
    /// Subscribe to \see{TransactedFileTransactionEvents}.
    /// \param[in] dirty == true, Subcribe.
    /// dirty == false, Unsubscribe.
    virtual void SetDirty () override;

    virtual void Init (
        TransactedFile *file_,
        OffsetType offset_);

    /// \brief
    /// If needed (re)allocate space using \see{TransactedFile::GetAllocator}.
    virtual void AllocBlock ();
    /// \brief
    /// Default free implementation for single block objects.
    /// If your objects contain internal pointers to other
    /// blocks you will need to implement this method and
    /// properly free the containing blocks.
    virtual void FreeBlock ();
    /// \brief
    /// Flush the internal cache to file.
    virtual void Flush ();
    /// \brief
    /// Reload the internal cache from file.
    virtual void Reload ();

    struct BlockInfo {
        SerializableHeader header;
        std::size_t count{1};
    };
    using BlockMap = std::unordered_map<Block, BlockInfo>;
    virtual void GetBlockMap (
            BlockMap &allocatedBlockMap,
            BlockMap &referencedBlockMap) {
        RecordReference (file, offset, allocatedBlockMap);
    }
    static void RecordReference (
        TransactedFile *file,
        OffsetType offset,
        BlockMap &blockMap);

protected:
    // TransactedFileTransactionEvents
    /// \brief
    /// Transaction is commiting. Flush the internal cache to file.
    /// \param[in] file \see{TransactedFile} commiting the transaction.
    virtual void OnTransactedFileTransactionCommit (
        TransactedFile */*file*/,
        int phase) noexcept override;
    /// \brief
    /// Transaction is aborting. Reload the internal cache from file.
    /// \param[in] file \see{TransactedFile} aborting the transaction.
    virtual void OnTransactedFileTransactionAbort (
        TransactedFile */*file*/) noexcept override;

    virtual void OnTransactedFileOffsetDestroyed (
            TransactedFile */*file*/,
            OffsetType offset_) noexcept override {
        if (offset == offset_) {
            SetDestroyed ();
        }
    }
};

struct _LIB_THEKOGANS_UTIL_DECL ObjectRange : public BlockRange {
    /// \brief
    /// ctor. Reading.
    /// \param[in] file \see{TransactedFile} where the objects lives.
    /// \param[in] offset Object block offset within the file.
    /// \param[in] allocator \see{util::Allocator} in case \see{Range} needs to allocate.
    ObjectRange (
        TransactedFile *file,
        OffsetType offset,
        bool nothrow = false,
        util::Allocator::SharedPtr allocator = DefaultAllocator::Instance ());
    /// \brief
    /// ctor. Writing.
    /// \param[in] file \see{TransactedFile} where the objects lives.
    /// \param[in] offset Object block offset within the file.
    /// \param[in] object Object we're writing. Use size to construct the header.
    /// \param[in] allocator \see{util::Allocator} in case \see{Range} needs to allocate.
    ObjectRange (
        TransactedFile *file,
        OffsetType offset,
        Object &object,
        util::Allocator::SharedPtr allocator = DefaultAllocator::Instance ());
};

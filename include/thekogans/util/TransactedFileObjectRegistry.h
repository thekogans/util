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

#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace thekogans {
    namespace util {

        struct _LIB_THEKOGANS_UTIL_DECL TransactedFileObjectRegistry :
                public TransactedFile::Object,
                public Subscriber<TransactedFile::ObjectEvents> {
            THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (TransactedFileObjectRegistry)

            static constexpr std::size_t SLAB_SHIFT = 16; // 65,536 slots per slab
            static constexpr std::size_t SLAB_SIZE = 1ull << SLAB_SHIFT;
            static constexpr std::size_t SLAB_MASK = SLAB_SIZE - 1;
            static constexpr std::size_t MAX_SLABS = 1024; // Up to 67,108,864 objects (8 KB directory)

            struct Token {
                using IndexType = std::uint32_t;
                static constexpr std::size_t IndexTypeSize = Width<IndexType>::value;
                using GenerationType = std::uint32_t;
                static constexpr std::size_t GenerationTypeSize = Width<GenerationType>::value;
                using ValueType = std::uint64_t;
                static constexpr std::size_t ValueTypeSize = Width<ValueType>::value;

                static constexpr IndexType BAD_INDEX = 0xFFFFFFFFu;
                static constexpr ValueType BAD_VALUE = 0xFFFFFFFFFFFFFFFFull;

                static constexpr ValueType MakeValue(IndexType index, GenerationType generation) noexcept {
                    return (static_cast<ValueType> (generation) << 32) | static_cast<ValueType> (index);
                }
                static constexpr IndexType GetIndex (ValueType v) noexcept {
                    return static_cast<IndexType> (v & 0xFFFFFFFFull);
                }
                static constexpr GenerationType GetGeneration(ValueType v) noexcept {
                    return static_cast<GenerationType> (v >> 32);
                }
            };

        private:
            struct Header {
                Token::GenerationType slotCount{0};
                Token::IndexType freeListHead{BAD_INDEX};
                TransactedFile::AddressType slabs[MAX_SLABS];

                static constexpr std::size_t SIZE =
                    UI32_SIZE +                                  // magic
                    Token::GenerationTypeSize +                  // count
                    Token::IndexTypeSize +                       // freeList
                    TransactedFile::AddressTypeSize * MAX_SLABS; // slabs
            } header;

            struct Entry {
                Token::CounterType references{0};
                Token::GenerationType generation{0};
                TransactedFile::AddressType offset{0};
                Token::IndexType freeNext{Token::BAD_INDEX};

                static constexpr std::size_t SIZE =
                    Token::CounterTypeSize +          // references
                    Token::GenerationTypeSize +       // generation
                    TransactedFile::AddressTypeSize + // offset
                    Token::IndexTypeSize;             // freeNext
            };

            friend Serializer &operator >> (Serializer &serializer, Entry &entry);
            friend Serializer &operator << (Serializer &serializer, const Entry &entry);

            struct alignas(64) Slot {
                Entry entry{};                                              // Disk payload
                Token::IndexType index{Token::BAD_INDEX};                   // Immutable once initialized
                std::atomic<Token::GenerationType> generation{0};           // Live generation generation
                std::atomic<Token::IndexType> freeNext{Token::BAD_INDEX};   // Treiber freelist link
                std::atomic<bool> dirty{false};                             // Dirty-list claim gate
                Slot *dirtyNext{nullptr};                                   // Intrusive dirty-list link
                SpinLock spinLock{};                                        // Per-slot object lifetime lock
                TransactedFile::Object::WeakPtr object{};                   // Single-owner weak reference
            };

            friend Serializer &operator >> (Serializer &serializer, Slot &slot);
            friend Serializer &operator << (Serializer &serializer, Slot &slot);

            struct DirtySlot {
                Token::IndexType index;
                Slot *slot;
            };

            struct Slab {
                TransactedFile::AddressType offset{0};
                std::unique_ptr<Slot[]> slots;

                Slab (TransactedFile *file,
                    Token::IndexType baseIndex,
                    TransactedFile::AddressType offset_ = 0);
            };

            // Pack {index, tag} into 64-bit atomic for ABA-free Treiber stack
            static constexpr std::uint64_t PackHead (Token::IndexType index, std::uint32_t tag) noexcept {
                return (static_cast<std::uint64_t>(tag) << 32) | static_cast<std::uint64_t>(index);
            }
            static constexpr Token::IndexType UnpackIndex (std::uint64_t head) noexcept {
                return static_cast<Token::IndexType>(head & 0xFFFFFFFFull);
            }
            static constexpr std::uint32_t UnpackTag (std::uint64_t head) noexcept {
                return static_cast<std::uint32_t>(head >> 32);
            }

            std::atomic<Slab *> slabs_[MAX_SLABS]{};
            std::atomic<Token::IndexType> slotCount_{0};
            std::atomic<std::uint64_t> freeListHead_{PackHead(Token::BAD_INDEX, 0)};
            std::atomic<Slot*> dirtyListHead_{nullptr};
            std::atomic<bool> dirty_{false};
            std::mutex slabGrowMutex_; // Only taken once per 65,536 brand-new allocations

            Slab *GetOrFaultSlab (std::size_t slabIndex) noexcept;
            Slot *GetSlotByIndex (Token::IndexType index) noexcept;
            Slot *AllocSlot () noexcept;
            bool FreeSlot (Slot *slot) noexcept;
            void MarkSlotDirty (Slot *slot) noexcept;
            void GetDirtySlots (std::vector<Slot *> &slots);

        public:
            TransactedFileObjectRegistry ();
            ~TransactedFileObjectRegistry ();

            template<typename T, typename... Args>
            typename T::SharedPtr GetOrCreateObject (
                    Token::ValueType token,
                    Args&&... args) {
                Slot *slot = GetSlotByIndex (Token::GetIndex (token));
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->generation.load (std::memory_order_acquire) == Token::GetGeneration (token))) {
                        if (auto existing = slot->object.GetSharedPtr ()) {
                            return existing;
                        }
                        typename T:SharedPtr object = TransactedFile::Object::Create<T> (
                            file, slot->entry.offset, std::forward<Args> (args)...);
                        if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                            object->token = token;
                            object->Producer<ObjectEvents>::Subscriber (*this);
                            slot->object = object;
                        }
                        return object;
                    }
                }
                return nullptr;
            }

            Token::ValueType AddObject (TransactedFile::Object *object);
            void AddObjectReference (Token::ValueType value);
            void ReleaseObjectReference (Token::ValueType value);

        protected:
            // Serializable
            virtual void Read (Serializer &serializer) override;
            virtual void Write (Serializer &serializer) override;

            // TransactedFile::Object
            static void FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset);
            virtual void SetDirty () override;
            virtual void GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) override;

            // Subscriber<TransactedFile::ObjectEvents>
            virtual void OnTransactedFileObjectAllocBlock (TransactedFile::Object::SharedPtr object) noexcept override;
        };

    } // namespace util
} // namespace thekogans

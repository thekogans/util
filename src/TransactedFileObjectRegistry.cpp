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

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (thekogans::util::TransactedFileObjectRegistry, 1, 0)

        Serializer &operator >> (Serializer &serializer, TransactedFileObjectRegistry::Header &header) {
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFileObjectRegistry::Header &header) {
            return serializer;
        }

        Serializer &operator >> (Serializer &serializer, TransactedFileObjectRegistry::Entry &entry) {

            serializer >> references > generation >> offset >> next;
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFileObjectRegistry::Entry &entry) {
            serializer << references << generation << offset << next;
            return serializer;
        }

        Serializer &operator >> (Serializer &serializer, Slot &slot) {
            serializer >> slot.entry;
            slot.generation = slot.entry.generation;
            slot.freeNext = slot.entry.freeNext;
            slot.dirty = false;
            slot.dirtyNext = nullptr;
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, Slot &slot) {
            slot.entry.generation = slot.generation;
            slot.entry.freeNext = slot.freeNext;
            serializer << slot.entry;
            slot.dirty = false;
            slot.dirtyNext = nullptr;
            return serializer;
        }

        TransactedFileObjectRegistry::Slab::Slab (
                TransactedFile *file,
                Token::IndexType baseIndex,
                TransactedFile::AddressType offset_ = 0) :
                offset (offset_),
                slots (new Slot[slotsPerSlab]) {
            if (offset != 0) {
                TransactedFile::BlockRange tange (file, offset);
                for (Token::IndexType i = 0; i < slotsPerSlab; ++i) {
                    range >> slots[i];
                    slots[i].index = baseIndex + i;
                }
            }
            else {
                for (Token::IndexType i = 0; i < slotsPerSlab; ++i) {
                    slots[i].index = baseIndex + i;
                }
            }
        }

        TransactedFileObjectRegistry::Slab *TransactedFileObjectRegistry::GetSlab (std::size_t slabIndex) noexcept {
            if (THEKOGANS_UTIL_LIKELY (slabIndex < header.maxSlabs)) {
                Slab *slab = slabs_[slabIndex].load (std::memory_order_acquire);
                if (THEKOGANS_UTIL_UNLIKELY (slab == nullptr)) {
                    LockGuard<SpinLock> guard (spinLock_);
                    slab = slabs_[slabIndex].load (std::memory_order_relaxed);
                    if (THEKOGANS_UTIL_LIKELY (slab == nullptr)) {
                        Slab *slab = new Slab (file, header.slabs[slabIndex], slabIndex << slabShift);
                        slabs_[slabIndex].store (slab, std::memory_order_release);
                        if (THEKOGANS_UTIL_UNLIKELY (slab->offset == 0)) {
                            // FIXME: think about forming a dirty slab chain like with slots.
                            SetDirty ();
                        }
                    }
                }
                return slab;
            }
            return nullptr;
        }

        TransactedFileObjectRegistry::Slot *TransactedFileObjectRegistry::GetSlot (Token::IndexType slotIndex) noexcept {
            if (THEKOGANS_UTIL_LIKELY (slotIndex != 0)) {
                Slab *slab = GetSlab (slotIndexindex >> slabShift);
                return slab != nullptr ? &slab->slots[slotIndex & slabMask] : nullptr;
            }
            return nullptr;
        }

        TransactedFileObjectRegistry::Slot *TransactedFileObjectRegistry::AllocSlot () noexcept {
            ui64 head = freeSlotHead_.load (std::memory_order_acquire);
            while (true) {
                ui32 index = Token::GetIndex (head);
                if (index == 0) {
                    break;
                }
                ui32 generation = Token::GetGeneration (head);
                Slot *slot = GetSlot (index);
                Token::IndexType next = slot->freeNext.load (std::memory_order_relaxed);
                Token::ValueType desired = Token::MakeValue (next, generation + 1);
                if (freeSlotHead_.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    slot->freeNext.store (Token::BAD_INDEX, std::memory_order_relaxed);
                    return slot;
                }
            }
            Token::IndexType index = slotCount_.fetch_add (1, std::memory_order_relaxed);
            return GetSlot (index);
        }

        bool TransactedFileObjectRegistry::FreeSlot (Slot *slot) noexcept {
            slot->references = 0;
            slot->offset = 0;
            ++slot->generation;
            slot->object.Reset ();
            MarkSlotDirty (slot);
            Token::ValueType head = freeSlotHead_.load (std::memory_order_acquire);
            while (true) {
                Token::IndexType currentHead = Token::GetIndex (head);
                Token::GenerationType generation = Token::GetGeneration (head);
                slot->freeNext.store (currentHead, std::memory_order_relaxed);
                Token::ValueType desired = Token::MakeValue (index, generation + 1);
                if (freeSlotHead_.compare_exchange _weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return true;
                }
            }
        }

        void TransactedFileObjectRegistry::MarkSlotDirty (Slot *slot) noexcept {
            if (!slot->dirty.exchange (true, std::memory_order_acq_rel)) {
                Slot *head = dirtySlotHead_.load (std::memory_order_relaxed);
                do {
                    slot->dirtyNext = head;
                } while (!dirtySlotHead_.compare_exchange_weak (
                        head, slot,
                        std::memory_order_release,
                        std::memory_order_relaxed));
                ++dirtySlotCount_;
                SetDirty ();
            }
        }

        void TransactedFileObjectRegistry::GetDirtySlots (std::vector<Slot *> &slots) {
            slots.clear ();
            slots.reserve (dirtySlotCount_.exchange (0, std::memory_order_acq_rel));
            Slot *curr = dirtySlotHead_.exchange (nullptr, std::memory_order_acquire);
            while (curr != nullptr) {
                scratch.push_back (DirtySlot{curr->index, curr});
                Slot *next = curr->dirtyNext;
                curr->dirty.store (false, std::memory_order_release);
                curr->dirtyNext = nullptr;
                curr = next;
            }
            std::sort (scratch.begin (), scratch.end (),
                [] (const DirtyItem &a, const DirtyItem &b) noexcept {
                    return a.index < b.index;
                });
        }

        TransactedFileObjectRegistry::~TransactedFileObjectRegistry () {
            for (std::size_t i = 0; i < MAX_SLABS; ++i) {
                delete slabs_[i].load (std::memory_order_relaxed);
            }
        }

        void TransactedFileObjectRegistry::AddObject (TransactedFile::Object::SharedPtr object) {
            if (THEKOGANS_UTIL_UNLIKELY (object == nullptr)) {
                return Token::BAD_VALUE;
            }
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: TransactedFileObjectRegistry::Add can only be "
                    "called during transaction in progress and allocation phases (%s).",
                    TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            Slot *slot = AllocSlot ();
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                slot->offset = object->GetOffset ();
                slot->object.Reset (object);
                MarkSlotDirty (slot);
                object->token = Token::MakeValue (slot->index, slot->generation);
                object->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
            }
        }

        void TransactedFileObjectRegistry::AddObjectReference (Token::ValueType value) {
            if (THEKOGANS_UTIL_LIKELY (value != Token::BAD_VALUE)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileObjectRegistry::AddSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                Slot *slot = GetSlot (Token::GetIndex (value));
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->generation == Token::GetGeneration (value))) {
                        ++slot->references;
                        MarkSlotDirty (slot);
                    }
                }
            }
        }

        void TransactedFileObjectRegistry::ReleaseObjectReference (Token::ValueType value) {
            if (THEKOGANS_UTIL_LIKELY (value != Token::BAD_VALUE)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFileObjectRegistry::ReleaseSharedRef can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                TransactedFile::AddressType offset{0};
                Slot *slot = GetSlot (Token::GetIndex (value));
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->generation == Token::GetGeneration (value))) {
                        THEKOGANS_UTIL_ASSERT (slot->references > 0, "Underflow in ReleaseReference.");
                        if (--slot->references == 0) {
                            offset = slot->offset;
                            FreeSlot (slot);
                        }
                    }
                }
                if (THEKOGANS_UTIL_UNLIKELY (offset != 0)) {
                    TransactedFile::Object::DestroyObject (file, offset);
                }
            }
        }

        // Serializable
        std::size_t TransactedFileObjectRegistry::Size (Serializer &serializer) noexcept {
            return header.Size ();
        }

        void TransactedFileObjectRegistry::Read (Serializer &serializer) {
        }

        void TransactedFileObjectRegistry::Write (Serializer &serializer) {
            serializer << MAGIC32 << header;
        }

        // TransactedFile::Object
        void TransactedFileObjectRegistry::FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                TransactedFile::ObjectRange range (file, offset);
                if (THEKOGANS_UTIL_LIKELY (range.context.WeakCompare ({TYPE, VERSION}))) {
                    ui32 magic;
                    range >> magic;
                    if (THEKOGANS_UTIL_LIKELY (magic == MAGIC32)) {
                        Header header;
                        range >> header;
                        TransactedFile::Allocator *allocator = file->GetAllocator ();
                        for (std::size_t i = 0; i < header.slabCount; ++i) {
                            allocator->Free (header.slabs[i]);
                        }
                    }
                    TransactedFile::Object::FreeObject (file, offset);
                }
            }
        }

        void TransactedFileObjectRegistry::SetDirty () {
            if (!dirty.exchange (true, std::memory_order_acq_rel)) {
                Object::SetDirty ();
            }
        }

        void TransactedFileObjectRegistry::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
            for (const auto &slot : slots) {
                if (slot.offset != 0) {
                    RecordReference (file, slot.offset, referencedBlockMap);
                }
            }
        }

        // Subscriber<TransactedFileObjectEvents>
        void TransactedFileObjectRegistry::OnTransactedFileObjectAllocBlock (
                TransactedFile::Object::SharedPtr object) noexcept {
            if (THEKOGANS_UTIL_LIKELY (object != nullptr && object->token != Token::BAD_VALUE)) {
                Slot *slot = GetSlot (Token::GetIndex (object->token));
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    if (THEKOGANS_UTIL_LIKELY (slot->generation == Token::GetGeneration (object->token))) {
                        slot->offset = object->GetOffset ();
                        MarkSlotDirty (slot);
                    }
                }
            }
        }

    } // namespace util
} // namespace thekogans

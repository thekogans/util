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
#include "thekogans/util/TransactedFile.h"

namespace thekogans {
    namespace util {

        THEKOGANS_UTIL_IMPLEMENT_TRANSACTED_FILE_OBJECT (thekogans::util::TransactedFile::ObjectDepot, 1, 0)

        Serializer &operator >> (Serializer &serializer, TransactedFile::ObjectDepot::Header &header) {
            serializer >> header.maxSlabs >> header.maxSlotsPerSlab >> header.slotCount >> header.freeHead;
            header.slabs.resize (header.maxSlabs);
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                serializer >> header.slabs[i];
            }
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFile::ObjectDepot::Header &header) {
            serializer << header.maxSlabs << header.maxSlotsPerSlab << header.slotCount << header.freeHead;
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                serializer << header.slabs[i];
            }
            return serializer;
        }

        Serializer &operator >> (Serializer &serializer, TransactedFile::ObjectDepot::Slot &slot) {
            ui32 freeNext;
            serializer >> slot.handle.generation >> slot.references >> slot.offset >> freeNext;
            slot.freeNext.store (freeNext, std::memory_order_relaxed);
            return serializer;
        }

        Serializer &operator << (Serializer &serializer, const TransactedFile::ObjectDepot::Slot &slot) {
            serializer << slot.handle.generation << slot.references << slot.offset << slot.freeNext.load (std::memory_order_relaxed);
            return serializer;
        }

        TransactedFile::ObjectDepot::Slab::Slab (
                TransactedFile *file,
                TransactedFile::AddressType &offset,
                ui32 maxSlots,
                ui32 baseIndex) :
                slots (maxSlots) {
            if (offset != 0) {
                TransactedFile::BlockRange range (file, offset);
                for (ui32 i = 0; i < maxSlots; ++i) {
                    range >> slots[i];
                    slots[i].handle.index = baseIndex + i;
                }
            }
            else {
                offset = file->GetAllocator ()->Alloc (Slot::SIZE * maxSlots);
                TransactedFile::BlockRange range (file, offset, false);
                for (ui32 i = 0; i < maxSlots; ++i) {
                    range << slots[i];
                    slots[i].handle.index = baseIndex + i;
                }
            }
        }

        TransactedFile::ObjectDepot::Slab *TransactedFile::ObjectDepot::GetSlab (ui32 index) {
            Slab *slab = nullptr;
            if (THEKOGANS_UTIL_LIKELY (index < header.maxSlabs)) {
                slab = slabs[index].load (std::memory_order_acquire);
                if (THEKOGANS_UTIL_UNLIKELY (slab == nullptr)) {
                    LockGuard<SpinLock> guard (spinLock);
                    slab = slabs[index].load (std::memory_order_relaxed);
                    if (THEKOGANS_UTIL_LIKELY (slab == nullptr)) {
                        if (header.slabs[index] == 0) {
                            SetDirty ();
                        }
                        slabs[index].store (
                            new Slab (file, header.slabs[index], header.maxSlotsPerSlab, index << slabShift),
                            std::memory_order_release);
                    }
                }
            }
            return slab;
        }

        TransactedFile::ObjectDepot::Slot *TransactedFile::ObjectDepot::GetSlot (ui32 index) {
            if (THEKOGANS_UTIL_LIKELY (index != slotCount.load (std::memory_order_acquire))) {
                Slab *slab = GetSlab (index >> slabShift);
                if (THEKOGANS_UTIL_LIKELY (slab != nullptr)) {
                    return &slab->slots[index & slabMask];
                }
            }
            return nullptr;
        }

        TransactedFile::ObjectDepot::Slot *TransactedFile::ObjectDepot::AllocSlot () {
            Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (head.index != 0) {
                Slot *slot = GetSlot (head.index);
                Object::Handle desired{slot->freeNext.load (std::memory_order_relaxed), head.generation + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    slot->freeNext.store (0, std::memory_order_relaxed);
                    return slot;
                }
            }
            return GetSlot (slotCount.fetch_add (1, std::memory_order_relaxed) + 1);
        }

        void TransactedFile::ObjectDepot::FreeSlot (Slot *slot) noexcept {
            ++slot->handle.generation;
            slot->references = 0;
            slot->offset = 0;
            slot->object.Reset ();
            MarkSlotDirty (slot);
            Object::Handle head = freeHead.load (std::memory_order_acquire);
            while (true) {
                slot->freeNext.store (head.index, std::memory_order_relaxed);
                Object::Handle desired{head.index, head.generation + 1};
                if (freeHead.compare_exchange_weak (
                        head, desired,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return;
                }
            }
        }

        void TransactedFile::ObjectDepot::MarkSlotDirty (Slot *slot) noexcept {
            if (!slot->dirty.exchange (true, std::memory_order_acq_rel)) {
                Slot *head = dirtyHead.load (std::memory_order_relaxed);
                do {
                    slot->dirtyNext = head;
                } while (!dirtyHead.compare_exchange_weak (
                        head, slot,
                        std::memory_order_release,
                        std::memory_order_relaxed));
                SetDirty ();
            }
        }

        void TransactedFile::ObjectDepot::GetDirtySlots (std::vector<Slot *> &slots) {
            slots.clear ();
            Slot *curr = dirtyHead.exchange (nullptr, std::memory_order_acquire);
            while (curr != nullptr) {
                slots.push_back (curr);
                Slot *next = curr->dirtyNext;
                curr->dirty.store (false, std::memory_order_release);
                curr->dirtyNext = nullptr;
                curr = next;
            }
            std::sort (slots.begin (), slots.end (),
                [](const Slot *a, const Slot *b) noexcept {
                    return a->handle.index < b->handle.index;
                });
            dirty.store (false, std::memory_order_relaxed);
        }

        TransactedFile::ObjectDepot::ObjectDepot (
            ui32 maxSlabs,
            ui32 maxSlotsPerSlab) :
            header (Align (maxSlabs), Align (maxSlotsPerSlab)),
            slabShift (countr_zero (header.maxSlabs)),
            slabMask ((1u << slabShift) - 1),
            slabs (header.maxSlabs) {}

        TransactedFile::ObjectDepot::~ObjectDepot () {
            for (std::size_t i = 0; i < header.maxSlabs; ++i) {
                delete slabs[i].exchange (nullptr, std::memory_order_relaxed);
            }
        }

        TransactedFile::Object::Handle TransactedFile::ObjectDepot::AddObject (TransactedFile::Object *object) {
            if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                    THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                        "Structural Logic Error: TransactedFile::ObjectDepot::Add can only be "
                        "called during transaction in progress and allocation phases (%s).",
                        TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
                }
                Slot *slot = AllocSlot ();
                if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                    LockGuard<SpinLock> guard (slot->spinLock);
                    slot->offset = object->GetOffset ();
                    slot->object.Reset (object);
                    object->Producer<TransactedFile::ObjectEvents>::Subscribe (*this);
                    MarkSlotDirty (slot);
                    return slot->handle;
                }
            }
            return Object::Handle{};
        }

        TransactedFile::Object::SharedPtr TransactedFile::ObjectDepot::GetObject (Object::Handle handle) {
            Slot *slot = GetSlot (handle.index);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                LockGuard<SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.generation == handle.generation)) {
                    if (auto existing = slot->object.GetSharedPtr ()) {
                        return existing;
                    }
                    TransactedFile::ObjectRange range (file, slot->offset);
                    TransactedFile::Object::SharedPtr object;
                    range >> object;
                    if (THEKOGANS_UTIL_LIKELY (object != nullptr)) {
                        object->handle = handle;
                        object->Producer<ObjectEvents>::Subscribe (*this);
                        slot->object = object;
                    }
                    return object;
                }
            }
            return nullptr;
        }

        void TransactedFile::ObjectDepot::AddObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: TransactedFile::ObjectDepot::AddSharedRef can only be "
                    "called during transaction in progress and allocation phases (%s).",
                    TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            Slot *slot = GetSlot (handle.index);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                LockGuard<SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.generation == handle.generation)) {
                    ++slot->references;
                    MarkSlotDirty (slot);
                }
            }
        }

        void TransactedFile::ObjectDepot::ReleaseObjectReference (Object::Handle handle) {
            if (THEKOGANS_UTIL_UNLIKELY (!file->CheckCanMutate ())) {
                THEKOGANS_UTIL_THROW_STRING_EXCEPTION (
                    "Structural Logic Error: TransactedFile::ObjectDepot::ReleaseSharedRef can only be "
                    "called during transaction in progress and allocation phases (%s).",
                    TransactedFile::Transaction::phaseName[file->GetTransactionPhase ()]);
            }
            TransactedFile::AddressType offset{0};
            Slot *slot = GetSlot (handle.index);
            if (THEKOGANS_UTIL_LIKELY (slot != nullptr)) {
                LockGuard<SpinLock> guard (slot->spinLock);
                if (THEKOGANS_UTIL_LIKELY (slot->handle.generation == handle.generation)) {
                    THEKOGANS_UTIL_ASSERT (slot->reference > 0, "Underflow in ReleaseReference.");
                    if (--slot->references == 0) {
                        offset = slot->offset;
                        FreeSlot (slot);
                    }
                }
            }
            if (offset != 0) {
                TransactedFile::Object::DestroyObject (file, offset);
            }
        }

        std::size_t TransactedFile::ObjectDepot::Size (Serializer &serializer) noexcept {
            return header.Size (serializer);
        }

        void TransactedFile::ObjectDepot::Read (Serializer &serializer) {
        }

        void TransactedFile::ObjectDepot::Write (Serializer &serializer) {
            header.slotCount = slotCount.load (std::memory_order_relaxed);
            header.freeHead = freeHead.load (std::memory_order_relaxed).index;
            serializer << MAGIC32 << header;
            std::vector<Slot *> dirtySlots;
            GetDirtySlots (dirtySlots);
            for (const Slot *slot : dirtySlots) {
                ui32 slabIndex = slot->handle.index >> slabShift;
                ui32 slotIndex = slot->handle.index & slabMask;
                Range range (file, header.slabs[slabIndex] + Slot::SIZE * slotIndex, Slot::SIZE, false);
                range << *slot;
            }
        }

        void TransactedFile::ObjectDepot::FreeObject (
                TransactedFile *file,
                TransactedFile::AddressType offset) {
            if (THEKOGANS_UTIL_LIKELY (file != nullptr && offset != 0)) {
                ObjectRange range (file, offset);
                Header header;
                range >> header;
                for (ui32 i = 0; i < header.maxSlabs; ++i) {
                    file->GetAllocator ()->Free (header.slabs[i]);
                }
                Object::FreeObject (file, offset);
            }
        }

        void TransactedFile::ObjectDepot::SetDirty () {
            if (!dirty.exchange (true, std::memory_order_acq_rel)) {
                Object::SetDirty ();
            }
        }

        void TransactedFile::ObjectDepot::GetBlockMap (
                BlockMap &allocatedBlockMap,
                BlockMap &referencedBlockMap) {
            Object::GetBlockMap (allocatedBlockMap, referencedBlockMap);
            for (ui32 i = 0; i < header.maxSlabs; ++i) {
                if (header.slabs[i] != 0) {
                    RecordReference (file, header.slabs[i], allocatedBlockMap);
                }
            }
        }

        void TransactedFile::ObjectDepot::OnTransactedFileObjectAllocBlock (TransactedFile::Object::SharedPtr object) noexcept {
            if (object != nullptr) {
                Object::Handle handle = object->GetHandle ();
                if (THEKOGANS_UTIL_LIKELY (handle.index != 0)) {
                    Slot *slot = GetSlot (handle.index);
                    if (slot != nullptr) {
                        LockGuard<SpinLock> guard (slot->spinLock);
                        if (slot->handle.generation == handle.generation) {
                            slot->offset = object->GetOffset ();
                            MarkSlotDirty (slot);
                        }
                    }
                }
            }
        }

    } // namespace util
} // namespace thekogans

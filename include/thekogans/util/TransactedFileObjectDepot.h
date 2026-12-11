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

struct _LIB_THEKOGANS_UTIL_DECL ObjectDepot :
        public Object,
        public Subscriber<ObjectEvents> {
    THEKOGANS_UTIL_DECLARE_TRANSACTED_FILE_OBJECT (ObjectDepot)

    static constexpr ui32 DEFAULT_MAX_SLABS = 1024;
    static constexpr ui32 DEFAULT_MAX_SLOTS_PER_SLAB = 1024;

private:
    struct Header {
        ui32 maxSlabs{DEFAULT_MAX_SLABS};
        ui32 maxSlotsPerSlab{DEFAULT_MAX_SLOTS_PER_SLAB};
        ui32 slotCount{1};
        ui32 freeHead{0};
        std::vector<TransactedFile::AddressType> slabs;

        Header (
            ui32 maxSlabs_ = DEFAULT_MAX_SLABS,
            ui32 maxSlotsPerSlab_ = DEFAULT_MAX_SLOTS_PER_SLAB) :
            maxSlabs (maxSlabs_),
            maxSlotsPerSlab (maxSlotsPerSlab_),
            slabs (maxSlabs, 0) {}

        inline std::size_t Size (Serializer & /*serializer*/) noexcept {
            return
                UI32_SIZE +                                 // magic
                UI32_SIZE +                                 // maxSlabs
                UI32_SIZE +                                 // maxSlotsPerSlab
                UI32_SIZE +                                 // slotCount
                UI32_SIZE +                                 // freeHead
                TransactedFile::AddressTypeSize * maxSlabs; // slabs
        }
    } header;

    friend Serializer &operator >> (Serializer &serializer, Header &header);
    friend Serializer &operator << (Serializer &serializer, const Header &header);

    struct alignas(64) Slot {
        Object::Handle handle{0, 0};               // Immutable once initialized
        ui32 references{0};
        TransactedFile::AddressType offset{0};
        std::atomic<ui32> freeNext{0};          // Treiber freelist link
        std::atomic<bool> dirty{false};         // Dirty-list claim gate
        Slot *dirtyNext{nullptr};               // Intrusive dirty-list link
        TransactedFile::Object::WeakPtr object; // Single-owner weak reference
        SpinLock spinLock;                      // Per-slot object lifetime lock

        static constexpr std::size_t SIZE = UI32_SIZE + UI32_SIZE + UI64_SIZE + UI32_SIZE;
    };

    friend Serializer &operator >> (Serializer &serializer, Slot &slot);
    friend Serializer &operator << (Serializer &serializer, const Slot &slot);

    ui32 maxSlots;
    ui32 slabShift;
    ui32 slabMask;
    std::atomic<ui32> slotCount{1};
    std::atomic<Object::Handle> freeHead{};
    std::atomic<Slot *> *slabs{nullptr};
    std::atomic<Slot *> dirtyHead{nullptr};
    std::atomic<bool> dirty{false};
    SpinLock spinLock;

    std::atomic<Slot *> *AllocSlabs ();
    void FreeSlabs ();
    Slot *GetSlab (
        ui32 index,
        bool existing);
    Slot *GetSlot (
        ui32 index,
        bool existing);
    Slot *AllocSlot ();
    void FreeSlot (Slot *slot) noexcept;
    void MarkSlotDirty (Slot *slot) noexcept;
    void GetDirtySlots (std::vector<Slot *> &slots);

public:
    ObjectDepot (
        ui32 maxSlabs = DEFAULT_MAX_SLABS,
        ui32 maxSlotsPerSlab = DEFAULT_MAX_SLOTS_PER_SLAB) :
        header (Align (maxSlabs), Align (maxSlotsPerSlab)),
        maxSlots (header.maxSlabs * header.maxSlotsPerSlab),
        slabShift (countr_zero (header.maxSlotsPerSlab)),
        slabMask ((1u << slabShift) - 1),
        slabs (AllocSlabs ()) {}
    ~ObjectDepot () {
        FreeSlabs ();
    }

    Object::Handle AddObject (Object::SharedPtr object);
    Object::SharedPtr GetObject (Object::Handle handle);
    ui32 GetObjectReferences (Object::Handle handle);
    void AddObjectReference (Object::Handle handle);
    void ReleaseObjectReference (Object::Handle handle);

    // Serializable
    virtual std::size_t Size (Serializer &serializer) noexcept override;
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
    virtual void OnTransactedFileObjectAllocBlock (
        TransactedFile::Object::SharedPtr object) noexcept override;
};

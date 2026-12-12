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

#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/TransactedFileTypeDictionary.h"
#include "thekogans/util/TransactedFileBTreeAllocator.h"
#include "thekogans/util/TransactedFileBTreeRegistry.h"
#include "thekogans/util/TransactedFileSlabObjectDepot.h"
#include "thekogans/util/TransactedFileBTree.h"
#include "thekogans/util/TransactedFileObjects.h"

using namespace thekogans::util;

// Gentle Verification Test Suite (Step-by-Step Logic Trace)
//
// Before unleashing multi-threaded torture, run these 6 deterministic single-threaded
// checks to trace every new code path (Address, ObjectDepot, Retain/Release, and TransactedFileBTree)
// and verify exact reference counts and disk offsets:
//
// 1. Unshared vs. Shared Coexistence in the Same B-Tree:
// 	• Create objA (unshared—do not call AddObject) and objB (shared—call hB = depot->AddObject(objB), verify depot->GetObjectReferences(hB) == 1).
// 	• Verify objA->GetAddress().IsHandle() == false and objB->GetAddress().IsHandle() == true.
// 	• Insert both into TransactedFileBTree: verify depot->GetObjectReferences(hB) == 2 (1 creator + 1 B-tree), while objA stays completely absent from ObjectDepot.
// 2. Cross-Tree / Multi-Key Sharing & Lazy Reload:
// 	• Insert objB into a second B-tree (or under a second key): verify GetObjectReferences(hB) == 3.
// 	• Release the creator's initial reference (depot->ReleaseObjectReference(hB)): verify GetObjectReferences(hB) == 2.
// 	• Commit transaction, close/reopen TransactedFile (or evict B-tree nodes from RAM), and look up both keys:
//    verify both resolve to the exact same in-memory Object::SharedPtr instance (ptr1.Get() == ptr2.Get()) via ObjectDepot's WeakPtr cache.
// 3. Overwrite Symmetry (Retain New Before Release Old):
// 	• Overwrite key 1 with objB itself (self-overwrite): verify GetObjectReferences(hB) stays 2 (never dips to 0 and destroys the object).
// 	• Overwrite key 1 with unshared objC: verify GetObjectReferences(hB) drops from 2 -> 1, and objC is retained via ObjectEvents.
// 4. Block Reallocation Event Routing (OnTransactedFileObjectAllocBlock):
// 	• Mutate objB so it grows and reallocates a new disk offset during a transaction.
// 	• Commit and reload: verify ObjectDepot updated Slot::offset without touching any B-tree Entry, and both B-trees still resolve the updated objB.
// 5. Final Reference Drop & Stale Handle Trap:
//  • Remove objB from the remaining B-tree: verify GetObjectReferences(hB) drops to 0, the slot is pushed onto freeHead
//    with incremented generation, and objB's disk block is freed in the file allocator.
//  • Verify depot->GetObject(hB) returns nullptr, depot->AddObjectReference(hB) throws, and depot->ReleaseObjectReference(hB)
//    throws—while depot->ReleaseObjectReference(Object::Handle{}) is a silent no-op.
// 6. Whole-Tree Destruction (TransactedFileBTree::FreeObject):
//  • Populate a B-tree with a mix of unshared objects and shared objects (also referenced elsewhere), then destroy the entire B-tree:
//    verify unshared blocks are freed, shared objects still referenced elsewhere decrement by 1 and survive, and shared objects only
//    held by that B-tree drop to 0 and free their blocks.

void RunObjectDepotTest (const std::string &dbPath) {
    {
        TransactedFile::SharedPtr file = TransactedFile::Create (
            HostEndian,
            dbPath,
            true,
            new TransactedFileTypeDictionary,
            new TransactedFileBTreeAllocator,
            new TransactedFileBTreeRegistry,
            new TransactedFileSlabObjectDepot,
            true);
        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *objectDepot = file->GetObjectDepot ();

        TransactedFile::Transaction transaction (file.Get ());

        // 1.
        auto objA = TransactedFile::Object::Create<StringObject> (
            file.Get (), 0, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA");
        THEKOGANS_UTIL_ASSERT (!objA->GetAddress ().IsHandle (), "Wrong address type on objA.");
        auto objB = TransactedFile::Object::Create<StringObject> (
            file.Get (), 0, "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB");
        auto hB = objectDepot->AddObject (objB);
        ui32 references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 1, "Invalid reference count %u.", references);
        THEKOGANS_UTIL_ASSERT (objB->GetAddress ().IsHandle (), "Wrong address type on objB.");

        // 1.3
        auto treeA = TransactedFile::Object::Create<TransactedFileBTree> (
            file.Get (), 0, StringKey::GetContext (), SerializableHeader (), true);
        registry->InsertValue ("treeA", treeA);
        treeA->Insert (new StringKey ("kA"), objA);
        THEKOGANS_UTIL_ASSERT (!objA->GetAddress ().IsHandle (), "Wrong address type on objA.");
        treeA->Insert (new StringKey ("kB"), objB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 2, "Invalid reference count %u.", references);

        // 2.
        auto treeB = TransactedFile::Object::Create<TransactedFileBTree> (
            file.Get (), 0, StringKey::GetContext (), SerializableHeader (), true);
        registry->InsertValue ("treeB", treeB);
        treeB->Insert (new StringKey ("kB"), objB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 3, "Invalid reference count %u.", references);
        objectDepot->ReleaseObjectReference (hB);
        references = objectDepot->GetObjectReferences (hB);
        THEKOGANS_UTIL_ASSERT (references == 2, "Invalid reference count %u.", references);

        transaction.Commit ();
    }
    TransactedFile::OffsetType objBOffset = 0;
    TransactedFile::Object::Address objBAddress{0};
    {
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *objectDepot = file->GetObjectDepot ();

        // 2.3
        TransactedFileBTree::SharedPtr treeA = registry->GetValue ("treeA");
        StringObject::SharedPtr objAB = treeA->Find (StringKey ("kB"));
        TransactedFileBTree::SharedPtr treeB = registry->GetValue ("treeB");
        StringObject::SharedPtr objBB = treeB->Find (StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (objAB.Get () == objBB.Get (), "objAB != objBB.");

        TransactedFile::Transaction transaction (file.Get ());

        // 3.
        ui32 references = objectDepot->GetObjectReferences (objAB->GetHandle ());
        bool result = treeA->InsertOrReplace (new StringKey ("kB"), objAB);
        THEKOGANS_UTIL_ASSERT (!result, "objA was not replaced.");
        THEKOGANS_UTIL_ASSERT (references == objectDepot->GetObjectReferences (objAB->GetHandle ()),
            "Invalid reference count %u.", references);
        auto objC = TransactedFile::Object::Create<StringObject> (
            file.Get (), 0, "CCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCCC");
        result = treeA->InsertOrReplace (new StringKey ("kB"), objC);
        references = objectDepot->GetObjectReferences (objAB->GetHandle ());
        THEKOGANS_UTIL_ASSERT (references == 1, "Invalid reference count %u.", references);

        // 4 preamble.
        objBOffset = objAB->GetOffset ();
        objBAddress = objAB->GetAddress ();
        objAB->SetValue (
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB"
            "BBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBBB");

        transaction.Commit ();
    }
    {
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *objectDepot = file->GetObjectDepot ();

        // 4.
        auto objB = objectDepot->GetObject (objBAddress.GetHandle ());
        THEKOGANS_UTIL_ASSERT (objBOffset != objB->GetOffset (), "objBOffset == objB->GetOffset ().");
        TransactedFileBTree::SharedPtr treeB = registry->GetValue ("treeB");
        TransactedFile::Object::SharedPtr treeBobjB = treeB->Find (StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (objB.Get () == treeBobjB.Get (), "objB != treeBobjB.");

        TransactedFile::Transaction transaction (file.Get ());

        // 5.
        bool result = treeB->Remove (StringKey ("kB"));
        THEKOGANS_UTIL_ASSERT (result, "Unable to remove objB.");
        objB = objectDepot->GetObject (objBAddress.GetHandle ());
        THEKOGANS_UTIL_ASSERT (!objB, "objB is still alive.");
        try {
            objectDepot->AddObjectReference (objBAddress.GetHandle ());
            THEKOGANS_UTIL_ASSERT (false, "objB is still alive.");
        }
        catch (...) {
        }
        try {
            objectDepot->ReleaseObjectReference (objBAddress.GetHandle ());
            THEKOGANS_UTIL_ASSERT (false, "objB is still alive.");
        }
        catch (...) {
        }
        objectDepot->ReleaseObjectReference ({});

        // 6.
        for (std::size_t i = 0, count = 1000; i < count; ++i) {
            StringKey::SharedPtr k = new StringKey ("key_" + std::to_string (i));
            StringValue::SharedPtr v = TransactedFile::Object::Create<StringObject> (file.Get (), 0, "value_" + std::to_string (i));
            if ((i % 3) == 0) {
                objectDepot->AddObject (v);
                if ((i % 5) == 0) {
                    registry->InsertValue (k->key, v);
                }
            }
            treeB->Insert (k, v);
        }

        transaction.Commit ();
    }
    {
        // 6.
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::Registry *registry = file->GetRegistry ();

        TransactedFile::Transaction transaction (file.Get ());
        registry->RemoveValue ("treeB");
        transaction.Commit ();
    }
    {
        // DB structural integrity check.
        TransactedFile::SharedPtr verifyFile = TransactedFile::Open (dbPath);
        TransactedFile::HeapWalker::ValidateHeap (verifyFile.Get (),
            [] (const TransactedFile::Block &block, const TransactedFile::Object::BlockInfo &info, std::size_t errorCode) -> bool {
                std::cout << TransactedFile::HeapWalker::errorStrings[errorCode] << " @" <<
                    block.GetOffset () << ", " << block.GetSize () << ", " << (block.IsFree () ? "free" : "allocated") << "\n";
                return true;
            });
        struct OrphanInfo {
            std::size_t count{0};
            std::size_t size{0};
        };
        HashedStringMapType<OrphanInfo> orphansMap;
        TransactedFile::HeapWalker::CheckForOrphans (verifyFile.Get (),
            [&orphansMap] (const TransactedFile::Block &block, const TransactedFile::Object::BlockInfo &info, std::size_t errorCode) -> bool {
                TransactedFile::ObjectRange orphanRange (block.GetFile (), block.GetOffset ());
                OrphanInfo &orphanInfo = orphansMap[orphanRange.context.type];
                ++orphanInfo.count;
                orphanInfo.size += block.GetSize ();
                return true;
            });
        for (const auto &[key, orphanInfo] : orphansMap) {
            std::cout << key.c_str () << " count: " << orphanInfo.count << " size: " << orphanInfo.size << "\n";
        }
    }
    std::cout << "done.\n";
}

int main (
        int /*argc*/,
        const char * /*argv*/ []) {
    RunObjectDepotTest ("test.db");
    return 0;
}

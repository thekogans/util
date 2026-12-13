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

#include <atomic>
#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/TransactedFileTypeDictionary.h"
#include "thekogans/util/TransactedFileBTreeAllocator.h"
#include "thekogans/util/TransactedFileBTreeRegistry.h"
#include "thekogans/util/TransactedFileSlabObjectDepot.h"
#include "thekogans/util/TransactedFileBTree.h"
#include "thekogans/util/TransactedFileObjects.h"

using namespace thekogans::util;

void TortureTestObjectDepot (const std::string &dbPath) {
    constexpr ui32 MAX_SLABS = 16;
    constexpr ui32 SLOTS_PER_SLAB = 16; // 256 max slots (slot 0 reserved -> 255 usable)
    constexpr ui32 BUCKETS = 256;
    constexpr int NUM_THREADS = 8;
    constexpr int OPS_PER_THREAD = 25000;

    auto startTime = std::chrono::steady_clock::now ();

    struct SharedEntry {
        std::atomic<ui64> rawHandle{0};
    };
    std::vector<SharedEntry> sharedTable (BUCKETS);
    std::atomic<std::size_t> counter{0};

    // =========================================================================
    // WAVE 1: Unthrottled Capacity Saturation & Treiber Freelist ABA Storm
    // =========================================================================
    {
        TransactedFile::SharedPtr file = TransactedFile::Create (
            HostEndian,
            dbPath,
            true,
            new TransactedFileTypeDictionary,
            new TransactedFileBTreeAllocator,
            new TransactedFileBTreeRegistry,
            new TransactedFileSlabObjectDepot (MAX_SLABS, SLOTS_PER_SLAB),
            true);

        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *depot = file->GetObjectDepot ();
        std::atomic<bool> start{false};
        std::atomic<ui64> capacityHits{0};

        TransactedFile::Transaction transaction (file.Get ());

        std::vector<std::thread> workers;
        for (int t = 0; t < NUM_THREADS; ++t) {
            workers.emplace_back ([&, t] () {
                std::mt19937 rng (1000 + t);
                std::uniform_int_distribution<int> opDist (0, 99);
                std::uniform_int_distribution<ui32> idxDist (0, BUCKETS - 1);

                while (!start.load (std::memory_order_acquire)) {
                    std::this_thread::yield ();
                }

                for (int op = 0; op < OPS_PER_THREAD; ++op) {
                    int choice = opDist (rng);
                    ui32 bucket = idxDist (rng);

                    if (choice < 40) {
                        // Unthrottled AddObject: slams past capacity and verifies clean {} backpressure
                        auto obj = TransactedFile::Object::Create<StringObject> (
                            file.Get (), 0, "wave1_t" + std::to_string (t) + "_op" + std::to_string (op));
                        TransactedFile::Object::Handle h = depot->AddObject (obj);
                        if (h) {
                            registry->InsertValue ("key_" + std::to_string (++counter), obj);
                            ui64 prev = sharedTable[bucket].rawHandle.exchange (h.value, std::memory_order_acq_rel);
                            if (prev != 0) {
                                depot->ReleaseObjectReference (TransactedFile::Object::Handle (prev));
                            }
                        }
                        else {
                            capacityHits.fetch_add (1, std::memory_order_relaxed);
                        }
                    }
                    else if (choice < 75) {
                        // Aggressive free-list recycling to drive ABA generation counters
                        ui64 prev = sharedTable[bucket].rawHandle.exchange (0, std::memory_order_acq_rel);
                        if (prev != 0) {
                            depot->ReleaseObjectReference (TransactedFile::Object::Handle (prev));
                        }
                    }
                    else {
                        // Stale handle probe (previous generation must always return nullptr)
                        ui64 raw = sharedTable[bucket].rawHandle.load (std::memory_order_acquire);
                        if (raw != 0) {
                            TransactedFile::Object::Handle curr (raw);
                            if (curr.GetGeneration () > 0) {
                                TransactedFile::Object::Handle stale (curr.GetIndex (), curr.GetGeneration () - 1);
                                THEKOGANS_UTIL_ASSERT (depot->GetObject (stale) == nullptr, "Wave 1: Stale handle resolved!\n");
                            }
                        }
                    }
                }
            });
        }

        start.store (true, std::memory_order_release);
        for (auto &w : workers) {
            w.join ();
        }

        // Top off any empty buckets so Wave 2 has a dense set of live handles
        for (ui32 i = 0; i < BUCKETS; ++i) {
            if (sharedTable[i].rawHandle.load (std::memory_order_relaxed) == 0) {
                auto obj = TransactedFile::Object::Create<StringObject> (
                    file.Get (), 0, "wave1_fill_" + std::to_string (i));
                TransactedFile::Object::Handle h = depot->AddObject (obj);
                if (h) {
                    sharedTable[i].rawHandle.store (h.value, std::memory_order_relaxed);
                    registry->InsertValue ("key_" + std::to_string (++counter), obj);
                }
            }
        }

        transaction.Commit ();
        std::cout << "Wave 1 complete (capacity hits: " << capacityHits.load () << ")\n";
    }

    // =========================================================================
    // WAVE 2: Cold-Miss Deserialization & Lazy Slab Loading Stampede
    // =========================================================================
    {
        // Reopen file: all slabs[i] == nullptr and all WeakPtr caches are cold
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::ObjectDepot *depot = file->GetObjectDepot ();

        std::atomic<bool> start{false};

        std::vector<std::thread> workers;
        for (int t = 0; t < NUM_THREADS; ++t) {
            workers.emplace_back ([&, t] () {
                while (!start.load (std::memory_order_acquire)) {
                    std::this_thread::yield ();
                }

                // Every thread marches sequentially through the EXACT same buckets in lockstep
                // to maximize simultaneous cold-slab and cold-object deserialization collisions!
                for (int pass = 0; pass < 20; ++pass) {
                    for (ui32 i = 0; i < BUCKETS; ++i) {
                        ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
                        if (raw != 0) {
                            TransactedFile::Object::Handle h (raw);
                            auto obj = depot->GetObject (h);
                            THEKOGANS_UTIL_ASSERT (obj != nullptr, "Wave 2: Cold GetObject returned nullptr!\n");
                            THEKOGANS_UTIL_ASSERT (obj->GetHandle () == h, "Wave 2: Handle mismatch after cold load!\n");
                        }
                    }
                }
            });
        }

        start.store (true, std::memory_order_release);
        for (auto &w : workers) {
            w.join ();
        }

        std::cout << "Wave 2 complete (cold stampede passed)\n";
    }

    // =========================================================================
    // WAVE 3: Live Block Reallocation + Transaction Abort (Incremental Rollback)
    // =========================================================================
    {
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *depot = file->GetObjectDepot ();

        // Snapshot committed values before mutating
        std::vector<std::string> committedStrings (BUCKETS);
        for (ui32 i = 0; i < BUCKETS; ++i) {
            ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
            if (raw != 0) {
                StringObject::SharedPtr obj = depot->GetObject (TransactedFile::Object::Handle (raw));
                THEKOGANS_UTIL_ASSERT (obj != nullptr, "Wave 3: Pre-abort lookup failed!\n");
                committedStrings[i] = obj->value;
            }
        }

        {
            TransactedFile::Transaction transaction (file.Get ());
            std::atomic<bool> start{false};

            std::vector<std::thread> workers;
            for (int t = 0; t < NUM_THREADS; ++t) {
                workers.emplace_back ([&, t] () {
                    while (!start.load (std::memory_order_acquire)) {
                        std::this_thread::yield ();
                    }

                    // Each thread mutates a disjoint stripe of live objects to force block reallocations
                    // while also churning free/alloc slots to dirty both slabs and slots
                    for (ui32 i = t; i < BUCKETS; i += NUM_THREADS) {
                        ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
                        if (raw != 0) {
                            TransactedFile::Object::Handle h (raw);
                            if ((i & 1) == 0) {
                                // Grow payload massively -> forces block reallocation -> OnTransactedFileObjectAllocBlock
                                StringObject::SharedPtr obj = depot->GetObject (h);
                                obj->value = std::string (2048, 'X') + "_uncommitted_" + std::to_string (i);
                                obj->SetDirty ();
                            }
                            else {
                                // Release & allocate new slot -> dirties slots and potentially new slabs
                                depot->ReleaseObjectReference (h);
                                auto replacement = TransactedFile::Object::Create<StringObject> (
                                    file.Get (), 0, "uncommitted_replacement_" + std::to_string (i));
                                depot->AddObject (replacement);
                                registry->InsertValue ("key_" + std::to_string (++counter), replacement);
                            }
                        }
                    }
                });
            }

            start.store (true, std::memory_order_release);
            for (auto &w : workers) {
                w.join ();
            }

            // Intentionally abort all mutations!
            //transaction.Abort ();
        }

        // Verify incremental Read() rolled back every single handle, refcount, and payload
        for (ui32 i = 0; i < BUCKETS; ++i) {
            ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
            if (raw != 0) {
                TransactedFile::Object::Handle h (raw);
                THEKOGANS_UTIL_ASSERT (depot->GetObjectReferences (h) == 1, "Wave 3: Refcount not reverted on abort!\n");
                StringObject::SharedPtr obj = depot->GetObject (h);
                THEKOGANS_UTIL_ASSERT (obj != nullptr, "Wave 3: Object lost after abort!\n");
                THEKOGANS_UTIL_ASSERT (obj->value == committedStrings[i], "Wave 3: Payload not reverted on abort!\n");
            }
        }

        std::cout << "Wave 3 complete (abort rollback verified)\n";
    }

    // =========================================================================
    // WAVE 4: Concurrent Multi-Tree Contention + Whole-Tree Destruction + Audit
    // =========================================================================
    {
        TransactedFile::SharedPtr file = TransactedFile::Open (dbPath);
        TransactedFile::Registry *registry = file->GetRegistry ();
        TransactedFile::ObjectDepot *depot = file->GetObjectDepot ();

        constexpr int NUM_TREES = 4;
        constexpr int KEYS_PER_TREE = 64;
        std::vector<TransactedFileBTree::SharedPtr> trees (NUM_TREES);

        {
            TransactedFile::Transaction transaction (file.Get ());

            for (int tr = 0; tr < NUM_TREES; ++tr) {
                trees[tr] = TransactedFile::Object::Create<TransactedFileBTree> (
                    file.Get (), 0, StringKey::GetContext (), SerializableHeader (), true);
                registry->InsertValue ("torture_tree_" + std::to_string (tr), trees[tr]);
            }

            // Collect compact list of live handles
            std::vector<TransactedFile::Object::Handle> liveHandles;
            for (ui32 i = 0; i < BUCKETS; ++i) {
                ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
                if (raw != 0) {
                    liveHandles.emplace_back (raw);
                }
            }

            std::atomic<bool> start{false};
            std::vector<std::thread> workers;
            if (!liveHandles.empty ()) {
                for (int t = 0; t < NUM_THREADS; ++t) {
                    workers.emplace_back ([&, t] () {
                        std::mt19937 rng (4000 + t);
                        std::uniform_int_distribution<int> opDist (0, 99);
                        std::uniform_int_distribution<int> treeDist (0, NUM_TREES - 1);
                        std::uniform_int_distribution<int> keyDist (0, KEYS_PER_TREE - 1);
                        std::uniform_int_distribution<std::size_t> handleDist (0, liveHandles.size () - 1);

                        while (!start.load (std::memory_order_acquire)) {
                            std::this_thread::yield ();
                        }

                        for (int op = 0; op < OPS_PER_THREAD / 2; ++op) {
                            int choice = opDist (rng);
                            int tr = treeDist (rng);
                            std::string kStr = "k_" + std::to_string (keyDist (rng));

                            if (choice < 45) {
                                // InsertOrReplace shared object across multiple B-trees concurrently
                                TransactedFile::Object::Handle h = liveHandles[handleDist (rng)];
                                auto obj = depot->GetObject (h);
                                if (obj != nullptr) {
                                    trees[tr]->InsertOrReplace (new StringKey (kStr), obj);
                                }
                            }
                            else if (choice < 80) {
                                // Concurrent Find & read
                                StringObject::SharedPtr found = trees[tr]->Find (StringKey (kStr));
                                if (found != nullptr) {
                                    THEKOGANS_UTIL_ASSERT (!found->value.empty (), "Wave 4: Empty string found!\n");
                                }
                            }
                            else {
                                // Concurrent Remove (triggers Address::Release -> ReleaseObjectReference)
                                trees[tr]->Remove (StringKey (kStr));
                            }
                        }
                    });
                }
            }

            start.store (true, std::memory_order_release);
            for (auto &w : workers) {
                w.join ();
            }

            // Release all initial creator references so ONLY B-trees own the surviving objects
            for (const auto &h : liveHandles) {
                depot->ReleaseObjectReference (h);
            }

            // Destroy 2 of the 4 B-trees completely (exercises TransactedFileBTree::FreeObject)
            registry->RemoveValue ("torture_tree_0");
            registry->RemoveValue ("torture_tree_2");

            transaction.Commit ();
        }

        // Final structural & orphan verification via HeapWalker
        TransactedFile::SharedPtr verifyFile = TransactedFile::Open (dbPath);
        std::size_t heapErrors = 0;
        TransactedFile::HeapWalker::ValidateHeap (verifyFile.Get (),
            [&heapErrors] (const TransactedFile::Block &block, const TransactedFile::Object::BlockInfo &, std::size_t errorCode) -> bool {
                ++heapErrors;
                std::cout << "HEAP ERROR: " << TransactedFile::HeapWalker::errorStrings[errorCode]
                    << " @" << block.GetOffset () << "\n";
                return true;
            });
        THEKOGANS_UTIL_ASSERT (heapErrors == 0, "Wave 4: ValidateHeap found %zu errors!\n", heapErrors);

        std::size_t orphanCount = 0;
        TransactedFile::HeapWalker::CheckForOrphans (verifyFile.Get (),
            [&orphanCount] (const TransactedFile::Block &block, const TransactedFile::Object::BlockInfo &, std::size_t) -> bool {
                ++orphanCount;
                std::cout << "ORPHAN BLOCK @" << block.GetOffset () << " size=" << block.GetSize () << "\n";
                return true;
            });
        THEKOGANS_UTIL_ASSERT (orphanCount == 0, "Wave 4: CheckForOrphans found %zu orphan blocks!\n", orphanCount);

        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds> (
            std::chrono::steady_clock::now () - startTime).count ();
        std::cout << "Wave 4 complete (0 heap errors, 0 orphans) in " << elapsedMs << " ms.\n";
    }
}

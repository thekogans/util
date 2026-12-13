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

#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <random>
#include "thekogans/util/TransactedFile.h"
#include "thekogans/util/TransactedFileTypeDictionary.h"
#include "thekogans/util/TransactedFileBTreeAllocator.h"
#include "thekogans/util/TransactedFileBTreeRegistry.h"
#include "thekogans/util/TransactedFileSlabObjectDepot.h"
#include "thekogans/util/TransactedFileBTree.h"
#include "thekogans/util/TransactedFileObjects.h"
#include "thekogans/util/Exception.h"
#include "thekogans/util/LoggerMgr.h"

using namespace thekogans::util;

void StressTestObjectDepot (const std::string &dbPath) {
    constexpr ui32 MAX_SLABS = 16;
    constexpr ui32 SLOTS_PER_SLAB = 16; // Small slabs force frequent slab-boundary crossings
    constexpr ui32 TOTAL_CAPACITY = MAX_SLABS * SLOTS_PER_SLAB;
    constexpr int NUM_THREADS = 8;
    constexpr int OPS_PER_THREAD = 50000;

    TransactedFile::SharedPtr file = TransactedFile::Create (
        HostEndian,
        dbPath,
        true,
        new TransactedFileTypeDictionary,
        new TransactedFileBTreeAllocator,
        new TransactedFileBTreeRegistry,
        new TransactedFileSlabObjectDepot (MAX_SLABS, SLOTS_PER_SLAB),
        true);

    TransactedFile::ObjectDepot *depot = file->GetObjectDepot ();

    struct SharedEntry {
        std::atomic<ui64> rawHandle{0};
    };
    std::vector<SharedEntry> sharedTable (TOTAL_CAPACITY);

    std::atomic<bool> start{false};
    std::atomic<ui32> activeObjects{0};

    {
        TransactedFile::Transaction transaction (file.Get ());

        std::vector<std::thread> workers;
        for (int t = 0; t < NUM_THREADS; ++t) {
            workers.emplace_back ([&, t] () {
                std::mt19937 rng (1337 + t);
                std::uniform_int_distribution<int> opDist (0, 99);
                std::uniform_int_distribution<ui32> idxDist (0, TOTAL_CAPACITY - 1);

                while (!start.load (std::memory_order_acquire)) {
                    std::this_thread::yield ();
                }

                for (int op = 0; op < OPS_PER_THREAD; ++op) {
                    int choice = opDist (rng);
                    ui32 bucket = idxDist (rng);

                    if (choice < 25) {
                        // IDEMPOTENT ADD (mints slot with references = 1)
                        if (activeObjects.fetch_add (1, std::memory_order_relaxed) < TOTAL_CAPACITY - NUM_THREADS) {
                            auto obj = TransactedFile::Object::Create<StringObject> (
                                file.Get (), 0, "thread_" + std::to_string (t) + "_op_" + std::to_string (op));
                            TransactedFile::Object::Handle h = depot->AddObject (obj);
                            if (h) {
                                ui64 prev = sharedTable[bucket].rawHandle.exchange (h.value, std::memory_order_acq_rel);
                                if (prev != 0) {
                                    depot->ReleaseObjectReference (TransactedFile::Object::Handle (prev));
                                    activeObjects.fetch_sub (1, std::memory_order_relaxed);
                                }
                            }
                            else {
                                activeObjects.fetch_sub (1, std::memory_order_relaxed);
                            }
                        }
                        else {
                            activeObjects.fetch_sub (1, std::memory_order_relaxed);
                        }
                    }
                    else if (choice < 70) {
                        // CONCURRENT LOOKUP + REF BUMP + REALLOCATION
                        ui64 raw = sharedTable[bucket].rawHandle.load (std::memory_order_acquire);
                        if (raw != 0) {
                            TransactedFile::Object::Handle h (raw);
                            THEKOGANS_UTIL_TRY {
                                depot->AddObjectReference (h);
                                auto obj = depot->GetObject (h);
                                if (obj != nullptr) {
                                    THEKOGANS_UTIL_ASSERT (obj->GetHandle () == h, "Handle mismatch.");
                                }
                                depot->ReleaseObjectReference (h);
                            }
                            THEKOGANS_UTIL_CATCH_AND_LOG
                        }
                    }
                    else if (choice < 90) {
                        // EXPLICIT RELEASE (drives Treiber freelist churn & generation bumps)
                        ui64 raw = sharedTable[bucket].rawHandle.exchange (0, std::memory_order_acq_rel);
                        if (raw != 0) {
                            depot->ReleaseObjectReference (TransactedFile::Object::Handle (raw));
                            activeObjects.fetch_sub (1, std::memory_order_relaxed);
                        }
                    }
                    else {
                        // STALE HANDLE PROBE
                        ui64 raw = sharedTable[bucket].rawHandle.load (std::memory_order_acquire);
                        if (raw != 0) {
                            TransactedFile::Object::Handle curr (raw);
                            TransactedFile::Object::Handle stale (curr.GetIndex (), curr.GetGeneration () - 1);
                            THEKOGANS_UTIL_ASSERT (depot->GetObject (stale) == nullptr, "Stale handle resolved.");
                        }
                    }
                }
            });
        }

        start.store (true, std::memory_order_release);
        for (auto &w : workers) {
            w.join ();
        }

        transaction.Commit ();
    }

    // Reopen & run HeapWalker + persistence audit on all surviving handles
    {
        TransactedFile::SharedPtr verifyFile = TransactedFile::Open (dbPath);
        TransactedFile::ObjectDepot *verifyDepot = verifyFile->GetObjectDepot ();
        for (ui32 i = 0; i < TOTAL_CAPACITY; ++i) {
            ui64 raw = sharedTable[i].rawHandle.load (std::memory_order_relaxed);
            if (raw != 0) {
                TransactedFile::Object::Handle h (raw);
                THEKOGANS_UTIL_ASSERT (verifyDepot->GetObjectReferences (h) == 1, "Refcount mismatch after reopen.");
                THEKOGANS_UTIL_ASSERT (verifyDepot->GetObject (h) != nullptr, "Missing object after reopen.");
            }
        }
        TransactedFile::HeapWalker::ValidateHeap (verifyFile.Get (),
            [] (const TransactedFile::Block &block, const TransactedFile::Object::BlockInfo &, std::size_t errorCode) -> bool {
                std::cout << TransactedFile::HeapWalker::errorStrings[errorCode] << " @" << block.GetOffset () << "\n";
                return true;
            });
    }
}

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
#include "thekogans/util/LoggerMgr.h"
#include "thekogans/util/ConsoleLogger.h"
#include "thekogans/util/Exception.h"

void RunObjectDepotTest (const std::string &dbPath);
void StressTestObjectDepot (const std::string &dbPath);
void TortureTestObjectDepot (const std::string &dbPath);

int main (
        int /*argc*/,
        const char * /*argv*/ []) {
#if defined (TOOLCHAIN_TYPE_Static)
    thekogans::util::StaticInit ();
#endif // defined (TOOLCHAIN_TYPE_Static)
    THEKOGANS_UTIL_LOG_INIT (
        thekogans::util::LoggerMgr::Debug,
        thekogans::util::LoggerMgr::All);
    THEKOGANS_UTIL_LOG_ADD_LOGGER (
        thekogans::util::Logger::SharedPtr (new thekogans::util::ConsoleLogger));
    THEKOGANS_UTIL_IMPLEMENT_LOG_FLUSHER;
    //RunObjectDepotTest ("test.db");
    StressTestObjectDepot ("test.db");
    //TortureTestObjectDepot ("test.db");
    return 0;
}

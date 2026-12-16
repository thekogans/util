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

#if !defined (__thekogans_util_Thread_h)
#define __thekogans_util_Thread_h

#include "thekogans/util/Environment.h"
#if defined (TOOLCHAIN_OS_Windows)
    #include "thekogans/util/os/windows/WindowsHeader.h"
#elif defined (TOOLCHAIN_OS_Linux) || defined (TOOLCHAIN_OS_OSX)
    #include <unistd.h>
    #include <pthread.h>
    #include <sched.h>
#endif // defined (TOOLCHAIN_OS_Windows)
#include <memory>
#include <functional>
#include <atomic>
#include <utility>
#include <tuple>
#include "thekogans/util/Config.h"
#include "thekogans/util/Types.h"
#include "thekogans/util/TimeSpec.h"
#include "thekogans/util/StringUtils.h"
#include "thekogans/util/Constants.h"
#include "thekogans/util/RefCounted.h"
#include "thekogans/util/Mutex.h"
#include "thekogans/util/Condition.h"
#include "thekogans/util/Singleton.h"

#if defined (TOOLCHAIN_OS_Windows)
    /// \brief
    /// Window specific thread handle type.
    using THEKOGANS_UTIL_THREAD_HANDLE = THEKOGANS_UTIL_HANDLE;
    /// \brief
    /// Window specific thread id type.
    using THEKOGANS_UTIL_THREAD_ID = DWORD;
    /// \def THEKOGANS_UTIL_IDLE_THREAD_PRIORITY
    /// Idle thread priority.
    #define THEKOGANS_UTIL_IDLE_THREAD_PRIORITY THREAD_PRIORITY_IDLE
    /// \def THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY
    /// Lowest thread priority.
    #define THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY THREAD_PRIORITY_LOWEST
    /// \def THEKOGANS_UTIL_LOW_THREAD_PRIORITY
    /// Low thread priority.
    #define THEKOGANS_UTIL_LOW_THREAD_PRIORITY THREAD_PRIORITY_BELOW_NORMAL
    /// \def THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY
    /// Normal thread priority.
    #define THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY THREAD_PRIORITY_NORMAL
    /// \def THEKOGANS_UTIL_HIGH_THREAD_PRIORITY
    /// High thread priority.
    #define THEKOGANS_UTIL_HIGH_THREAD_PRIORITY THREAD_PRIORITY_ABOVE_NORMAL
    /// \def THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY
    /// Highest thread priority.
    #define THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY THREAD_PRIORITY_HIGHEST
    /// \def THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY
    /// Real time thread priority.
    #define THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY THREAD_PRIORITY_TIME_CRITICAL
#else // defined (TOOLCHAIN_OS_Windows)
    /// \brief
    /// POSIX specific thread id type.
    using THEKOGANS_UTIL_THREAD_HANDLE = pthread_t;
    /// \brief
    /// Window specific thread id type.
    using THEKOGANS_UTIL_THREAD_ID = uint64_t;
    /// \brief
    /// This is a virtual priority range. When you call
    /// Thread::SetThreadPriority, it gets adjusted to a
    /// relative value between policy::min and policy::max.
    /// \def THEKOGANS_UTIL_IDLE_THREAD_PRIORITY
    /// Idle thread priority.
    #define THEKOGANS_UTIL_IDLE_THREAD_PRIORITY 0
    /// \def THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY
    /// Lowest thread priority.
    #define THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY 5
    /// \def THEKOGANS_UTIL_LOW_THREAD_PRIORITY
    /// Low thread priority.
    #define THEKOGANS_UTIL_LOW_THREAD_PRIORITY 10
    /// \def THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY
    /// Normal thread priority.
    #define THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY 15
    /// \def THEKOGANS_UTIL_HIGH_THREAD_PRIORITY
    /// High thread priority.
    #define THEKOGANS_UTIL_HIGH_THREAD_PRIORITY 20
    /// \def THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY
    /// Highest thread priority.
    #define THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY 25
    /// \def THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY
    /// Real time thread priority.
    #define THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY 30
#endif // defined (TOOLCHAIN_OS_Windows)
/// \def THEKOGANS_UTIL_INVALID_THREAD_HANDLE_VALUE
/// \see{THEKOGANS_UTIL_THREAD_HANDLE} initialization sentinal.
#define THEKOGANS_UTIL_INVALID_THREAD_HANDLE_VALUE 0

/// \def THEKOGANS_UTIL_MAX_THREAD_AFFINITY
/// Thread can run on any core.
#define THEKOGANS_UTIL_MAX_THREAD_AFFINITY thekogans::util::UI32_MAX

namespace thekogans {
    namespace util {

        /// \struct Thread Thread.h thekogans/util/Thread.h
        ///
        /// \brief
        /// Thread is a cross-platform wrapper around POSIX and Windows threads.
        /// Platform specific features like thread name, priority and affinity
        /// are handled in a sensical and uniform way.
        ///
        struct _LIB_THEKOGANS_UTIL_DECL Thread {
            /// \brief
            /// Alias for void (*) (THEKOGANS_UTIL_THREAD_HANDLE thread).
            using ExitFunc = std::function<void (THEKOGANS_UTIL_THREAD_HANDLE thread)>;
            /// \brief
            /// Alias for std::vector<ExitFunc>.
            using ExitFuncList = std::vector<ExitFunc>;
            /// \brief
            /// List of at exit functions.
            static ExitFuncList exitFuncList;

        protected:
            struct Impl : public RefCounted {
                THEKOGANS_UTIL_DECLARE_REF_COUNTED_POINTERS (Impl)

                /// \brief
                /// Callable constructed from the parameters passed to the
                /// perfect forwarding ctor.
                std::function<void ()> callable;
                /// \brief
                /// OS specific thread handle.
                THEKOGANS_UTIL_THREAD_HANDLE thread;
                /// \brief
                /// true = thread is joinable (waitable).
                bool joinable;
                /// \brief
                /// true = thread function and exit callbacks have finished.
                bool finished;
                /// \brief
                /// By it's very nature, thread is meant to be accessed
                // concurrently. Lock to protect access to above state.
                Mutex mutex;
                /// \brief
                ///
                Condition exitCondition;

                template<
                    typename F,
                    typename... Args>
                explicit Impl (
                    F &&f_,
                    Args &&... args_) :
                    callable ([args = std::make_tuple (std::forward<F> (f_), std::forward<Args> (args_)...)] () mutable {
                        std::apply (
                            [] (auto &&func, auto &&... params) {
                                // 3. Invoke directly. This cleanly bypasses the strict noexcept
                                // template resolution constraint of std::invoke.
                                std::forward<decltype (func)> (func)(std::forward<decltype (params)> (params)...);
                            },
                            std::move (args));
                    }),
                #if defined (TOOLCHAIN_OS_Windows)
                    thread (THEKOGANS_UTIL_INVALID_HANDLE_VALUE),
                #endif // defined (TOOLCHAIN_OS_Windows)
                    joinable (false),
                    finished (false) {}
                ~Impl () {
                    THEKOGANS_UTIL_TRY {
                        Detach ();
                    }
                    THEKOGANS_UTIL_CATCH_AND_IGNORE
                }

                void Create ();

                /// \brief
                /// Set thread name.
                /// \param[in] name Thread name.
                void SetName (const std::string &name);

                /// \brief
                /// Set thread priority.
                /// \param[in] priority Thread priority.
                void SetPriority (i32 priority);

                /// \brief
                /// Set thread affinity. This will bind the
                /// thread to a particular processor.
                /// \param[in] affinity Thread processor affinity.
                void SetAffinity (ui32 affinity);

                /// \brief
                /// Detach from the running thread.
                /// The thread continues running and pending Join calls return false.
                void Detach ();

                /// \brief
                /// Wait for thread to finish.
                /// \param[in] timeSpec How long to wait for.
                /// \return true = joined, false = timed out or no longer joinable
                /// IMPORTANT: timeSpec is a relative value.
                bool Join (const TimeSpec &timeSpec = TimeSpec::Infinite);

            private:
                /// \brief
                /// Thread function.
            #if defined (TOOLCHAIN_OS_Windows)
                static DWORD WINAPI ThreadProc (LPVOID data);
            #else // defined (TOOLCHAIN_OS_Windows)
                static void *ThreadProc (void *data);
            #endif // defined (TOOLCHAIN_OS_Windows)
            };
            Impl::SharedPtr impl;

        public:
            /// \brief
            /// Move ctor.
            /// \param[in] other Thread to move.
            Thread (Thread &&other) noexcept :
                impl (std::move (other.impl)) {}
            /// \brief
            /// Perfect forwarding ctor.
            /// \param[in] f_ Function object.
            /// \param[in] args_ Variable list of arguments passed to f_.
            template<
                typename F,
                typename... Args>
            explicit Thread (
                    F &&f,
                    Args &&... args) :
                    impl (new Impl (std::forward<F> (f), std::forward<Args> (args)...)) {
                impl->Create ();
            }

            /// \brief
            /// Move assignment operator.
            /// \param[in] other Thread to move assign.
            Thread &operator = (Thread &&other) noexcept;

            /// \brief
            /// Set thread name.
            /// \param[in] name Thread name.
            void SetName (const std::string &name);

            /// \brief
            /// Set thread priority.
            /// \param[in] priority Thread priority.
            void SetPriority (i32 priority);

            /// \brief
            /// Set thread affinity. This will bind the
            /// thread to a particular processor.
            /// NOTE: Unlike SetPriority, SetAffinity is an advisory function.
            /// It will do it's best to honor your request, but if it doesn't
            /// succeed, it won't complain.
            /// \param[in] affinity Thread processor affinity.
            void SetAffinity (ui32 affinity);

            /// \brief
            /// Detach from the running thread.
            /// The thread continues running and pending Join calls return false.
            void Detach ();

            /// \brief
            /// Wait for thread to finish.
            /// \param[in] timeSpec How long to wait for.
            /// \return true = joined, false = timed out or no longer joinable
            /// IMPORTANT: timeSpec is a relative value.
            bool Join (const TimeSpec &timeSpec = TimeSpec::Infinite);

            /// \brief
            /// Register an at exit function to be called when each thread terminates.
            /// \param[in] exitFunc At exit function to register.
            static void AddExitFunc (ExitFunc exitFunc);

            /// \brief
            /// Get scheduler policy.
            /// \return scheduling policy in effect for this thread.
            static i32 GetSchedulerPolicy ();
            /// \brief
            /// Priority range.
            /// first = lowest
            /// second = highest
            using PriorityRange = std::pair<i32, i32>;
            /// \brief
            /// Get policy priority range.
            /// \param[in] policy Policy for which to return priority range.
            /// \return Priority range for a given policy.
            static PriorityRange GetPriorityRange (i32 policy = GetSchedulerPolicy ());

            /// \brief
            /// "idle"
            static const char * const IDLE_THREAD_PRIORITY;
            /// \brief
            /// "lowest"
            static const char * const LOWEST_THREAD_PRIORITY;
            /// \brief
            /// "low"
            static const char * const LOW_THREAD_PRIORITY;
            /// \brief
            /// "normal"
            static const char * const NORMAL_THREAD_PRIORITY;
            /// \brief
            /// "high"
            static const char * const HIGH_THREAD_PRIORITY;
            /// \brief
            /// "highest"
            static const char * const HIGHEST_THREAD_PRIORITY;
            /// \brief
            /// "real_time"
            static const char * const REAL_TIME_THREAD_PRIORITY;
            /// \brief
            /// Convert integral priority to it's string equivalent.
            /// \param[in] priority Integral priority value.
            /// \return Priority string representation.
            static std::string priorityTostring (i32 priority);
            /// \brief
            /// Convert string priority to it's integral equivalent.
            /// \param[in] priority String priority representation.
            /// \return Priority integral value.
            static i32 stringToPriority (const std::string &priority);

            /// \brief
            /// Return current thread handle.
            /// \return Current thread handle.
            static THEKOGANS_UTIL_THREAD_HANDLE GetCurrThreadHandle () {
            #if defined (TOOLCHAIN_OS_Windows)
                return GetCurrentThread ();
            #else // defined (TOOLCHAIN_OS_Windows)
                return pthread_self ();
            #endif // defined (TOOLCHAIN_OS_Windows)
            }
            /// \brief
            /// Return this thread handle.
            /// \return this thread handle.
            inline THEKOGANS_UTIL_THREAD_HANDLE GetThreadHandle () const {
                return impl->thread;
            }

            /// \brief
            /// Return current thread id.
            /// \return Current thread id.
            static THEKOGANS_UTIL_THREAD_ID GetCurrThreadId () {
            #if defined (TOOLCHAIN_OS_Windows)
                return GetCurrentThreadId ();
            #elif defined (TOOLCHAIN_OS_Linux)
                return gettid ();
            #elif defined (TOOLCHAIN_OS_OSX)
                THEKOGANS_UTIL_THREAD_ID id;
                pthread_threadid_np (0, &id);
                return id;
            #endif // defined (TOOLCHAIN_OS_Windows)
            }
        #if defined (TOOLCHAIN_OS_Windows)
            /// \brief
            /// Return this thread id.
            /// \return this thread id.
            inline THEKOGANS_UTIL_THREAD_ID GetThreadId () const {
                return id;
            }
        #endif // defined (TOOLCHAIN_OS_Windows)

            /// \struct Thread::Backoff Thread.h thekogans/util/Thread.h
            ///
            /// \brief
            /// Implements an exponential thread contention management scheme.
            /// Used by Spin[RW]Lock. Use it in your threading and resource
            /// sharing algorithms to implement simple thread management to
            /// avoid the 'Thundering Herd' problem.
            struct _LIB_THEKOGANS_UTIL_DECL Backoff {
                /// \brief
                /// Default pause iterations before giving up the time slice.
                static const std::size_t DEFAULT_PAUSE_BEFORE_YIELD = 16;
                /// \brief
                /// Max pause before yield.
                static const std::size_t MAX_PAUSE_BEFORE_YIELD = SIZE_T_MAX / 2;

                /// \brief
                /// Max pause iterations before giving up the time slice.
                std::size_t maxPauseBeforeYield;
                /// \briwf
                /// Current pause count.
                std::size_t count;

                /// \brief
                /// ctor.
                /// \param[in] maxPauseBeforeYield_ Max pause iterations before giving up the time slice.
                Backoff (std::size_t maxPauseBeforeYield_ = DEFAULT_PAUSE_BEFORE_YIELD) :
                    maxPauseBeforeYield (MIN (maxPauseBeforeYield_, MAX_PAUSE_BEFORE_YIELD)),
                    count (1) {}

                /// \brief
                /// Pause the cpu or yield the time slice if we've been spinning too much.
                void Pause () {
                    if (count < maxPauseBeforeYield) {
                        Thread::Pause ();
                        count *= 2;
                    }
                    else {
                        // Pause is so long that we might as well
                        // yield CPU to scheduler.
                        Thread::YieldSlice ();
                    }
                }
                /// \brief
                /// Reset the current pause count to 1.
                inline void Reset () {
                    count = 1;
                }
            };

            /// \brief
            /// Put the thread to sleep without giving up the time slice.
            static void Pause ();
            /// \brief
            /// Yield the current thread's time slice.
            static void YieldSlice ();

            /// \brief
            /// Call registered at exit functions.
            /// \param[in] thread Terminating thread.
            static void AtExit (THEKOGANS_UTIL_THREAD_HANDLE thread);

            /// \brief
            /// Thread is neither copy constructable, nor assignable.
            THEKOGANS_UTIL_DISALLOW_COPY_AND_ASSIGN (Thread)
        };

    #if defined (TOOLCHAIN_OS_Windows)
        /// \brief
        /// Increament thread priority.
        /// \param[in] priority Priority to increment.
        /// \return Incremented priority.
        inline i32 IncPriority (i32 priority) {
            return priority == THEKOGANS_UTIL_IDLE_THREAD_PRIORITY ? THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY ? THEKOGANS_UTIL_LOW_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_LOW_THREAD_PRIORITY ? THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY ? THEKOGANS_UTIL_HIGH_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_HIGH_THREAD_PRIORITY ? THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY ? THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY :
                THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY;
        }
        /// \brief
        /// Add delta to the given thread priority.
        /// \param[in] priority Priority to increment.
        /// \param[in] delta Amount to add to the priority.
        /// \return Incremented priority.
        inline i32 AddPriority (
                i32 priority,
                i32 delta) {
            while (delta-- > 0) {
                priority = IncPriority (priority);
            }
            return priority;
        }
        /// \brief
        /// Decreament thread priority.
        /// \param[in] priority Priority to decrement.
        /// \return Decremented priority.
        inline i32 DecPriority (i32 priority) {
            return priority == THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY ? THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_HIGHEST_THREAD_PRIORITY ? THEKOGANS_UTIL_HIGH_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_HIGH_THREAD_PRIORITY ? THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_NORMAL_THREAD_PRIORITY ? THEKOGANS_UTIL_LOW_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_LOW_THREAD_PRIORITY ? THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY :
                priority == THEKOGANS_UTIL_LOWEST_THREAD_PRIORITY ? THEKOGANS_UTIL_IDLE_THREAD_PRIORITY :
                THEKOGANS_UTIL_IDLE_THREAD_PRIORITY;
        }
        /// \brief
        /// Subtract delta from the given thread priority.
        /// \param[in] priority Priority to decrement.
        /// \param[in] delta Amount to subtract from the priority.
        /// \return Decremented priority.
        inline i32 SubPriority (
                i32 priority,
                i32 delta) {
            while (delta-- > 0) {
                priority = DecPriority (priority);
            }
            return priority;
        }
    #else // defined (TOOLCHAIN_OS_Windows)
        /// \brief
        /// Increament thread priority.
        /// \param[in] priority Priority to increment.
        /// \return Incremented priority.
        inline i32 IncPriority (i32 priority) {
            return CLAMP (++priority,
                THEKOGANS_UTIL_IDLE_THREAD_PRIORITY,
                THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY);
        }
        /// \brief
        /// Add delta to the given thread priority.
        /// \param[in] priority Priority to increment.
        /// \param[in] delta Amount to add to the priority.
        /// \return Incremented priority.
        inline i32 AddPriority (
                i32 priority,
                i32 delta) {
            return CLAMP (priority + delta,
                THEKOGANS_UTIL_IDLE_THREAD_PRIORITY,
                THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY);
        }
        /// \brief
        /// Decreament thread priority.
        /// \param[in] priority Priority to decrement.
        /// \return Decremented priority.
        inline i32 DecPriority (i32 priority) {
            return CLAMP (--priority,
                THEKOGANS_UTIL_IDLE_THREAD_PRIORITY,
                THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY);
        }
        /// \brief
        /// Subtract delta to the given thread priority.
        /// \param[in] priority Priority to decrement.
        /// \param[in] delta Amount to subtract from the priority.
        /// \return Decremented priority.
        inline i32 SubPriority (
                i32 priority,
                i32 delta) {
            return CLAMP (priority - delta,
                THEKOGANS_UTIL_IDLE_THREAD_PRIORITY,
                THEKOGANS_UTIL_REAL_TIME_THREAD_PRIORITY);
        }
    #endif // defined (TOOLCHAIN_OS_Windows)

        /// \brief
        /// Convert thread handle to string representation.
        /// \param[in] thread Handle to convert.
        /// \param[in] format Conversion format.
        /// \return String representation of the thread handle.
        _LIB_THEKOGANS_UTIL_DECL std::string _LIB_THEKOGANS_UTIL_API FormatThreadHandle (
            THEKOGANS_UTIL_THREAD_HANDLE thread,
        #if defined (TOOLCHAIN_OS_Windows)
            const char *format = "%05u");
        #else // defined (TOOLCHAIN_OS_Windows)
            const char *format = "%p");
        #endif // defined (TOOLCHAIN_OS_Windows)

        /// \brief
        /// Convert thread id to string representation.
        /// \param[in] id Id to convert.
        /// \param[in] format Conversion format.
        /// \return String representation of the thread id.
        _LIB_THEKOGANS_UTIL_DECL std::string _LIB_THEKOGANS_UTIL_API FormatThreadId (
            THEKOGANS_UTIL_THREAD_ID id,
        #if defined (TOOLCHAIN_OS_Windows)
            const char *format = "%05u");
        #else // defined (TOOLCHAIN_OS_Windows)
            const char *format = THEKOGANS_UTIL_UI64_FORMAT);
        #endif // defined (TOOLCHAIN_OS_Windows)

        /// \struct ThreadReaper Thread.h thekogans/util/Thread.h
        ///
        /// \brief
        /// ThreadReaper is a \see{Singleton} whose job it is to wait for the
        /// given threads to exit, and join with them to release the system
        /// resources. It's utility is in tear down of cooperative thread pools.
        /// The pool wrapper can offload the actual waiting on the join to the
        /// reaper and go about it's business without being blocked (dtor?).
        struct _LIB_THEKOGANS_UTIL_DECL ThreadReaper : public Singleton<ThreadReaper> {
        private:
            /// \brief
            /// The reaper thread. Walks the threads vector, joining with them.
            Thread thread;
            /// \brief
            /// Zombie threads we need to reap.
            std::vector<Thread> threads;
            /// \brief
            /// We're a thread safe system singleton. We need to protect
            /// threads from concurrent access.
            Mutex mutex;
            /// \brief
            /// Signal to our worker that new souls arrived for reaping.
            Condition notEmpty;

        public:
            /// \brief
            /// ctor. Create our reaper thread.
            /// The thread is set to low priority to not interfere with
            /// main system functions. Reaping is an idle activity at best.
            ThreadReaper ();

            /// \brief
            /// Given a \see{Thread} to reap, create a lambda job that will wait for it to exit,
            /// join with it, and then delete the \see{Thread} wrapper.
            /// \param[in] thread \see{Thread} to reap.
            void ReapThreads (std::vector<Thread> &&threads_);
            /// \brief
            /// Add the given \see{Thread} to the threads queue and signal
            /// the reaper thread that there are fresh souls to reap.
            /// \param[in] thread \see{Thread} to reap.
            void ReapThread (Thread &&thread);
        };

    } // namespace util
} // namespace thekogans

#endif // !defined (__thekogans_util_Thread_h)

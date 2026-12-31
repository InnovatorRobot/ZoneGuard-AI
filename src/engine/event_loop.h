#ifndef ZoneGuardAI_ENGINE_EVENT_LOOP_H_
#define ZoneGuardAI_ENGINE_EVENT_LOOP_H_

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>

namespace ZoneGuardAI
{
namespace Engine
{
/**
 * Runs tasks one after the other on the thread that calls `run`, so what they use
 * needs no locks. Any thread may add tasks.
 */
class EventLoop
{
 public:
    using Task = std::function<void()>;

    /** Run a task after those already waiting. */
    void post(Task task);

    /** Run a task once after `delay`, or every `delay`. Returns its number. */
    std::int64_t startTimer(std::chrono::milliseconds delay, bool repeat, Task task);

    /** Does nothing when the timer has already run. */
    void stopTimer(std::int64_t timer);

    /** Returns after `quit`, once everything posted before it has run. */
    void run();

    /** Like `run`, but also returns after `time`. For tests. */
    void runFor(std::chrono::milliseconds time);

    void quit();

 private:
    using Clock = std::chrono::steady_clock;

    struct Timer
    {
        Clock::time_point next{};
        std::chrono::milliseconds interval{0};  // 0 for once
        Task task{};
    };

    void runUntil(Clock::time_point end);

    std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Task> tasks_{};
    std::map<std::int64_t, Timer> timers_{};
    std::int64_t next_timer_{1};
    bool quitting_{false};
};

}  // namespace Engine
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_ENGINE_EVENT_LOOP_H_

#include "engine/event_loop.h"

#include <algorithm>
#include <utility>

namespace ZoneGuardAI
{
namespace Engine
{
void EventLoop::post(Task task)
{
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        tasks_.push_back(std::move(task));
    }
    cv_.notify_one();
}

std::int64_t EventLoop::startTimer(std::chrono::milliseconds delay, bool repeat, Task task)
{
    std::int64_t number{0};
    {
        std::lock_guard<std::mutex> const lock{mutex_};
        number          = next_timer_++;
        timers_[number] = {Clock::now() + delay,
                           repeat ? delay : std::chrono::milliseconds{0},
                           std::move(task)};
    }
    cv_.notify_one();
    return number;
}

void EventLoop::stopTimer(std::int64_t timer)
{
    std::lock_guard<std::mutex> const lock{mutex_};
    timers_.erase(timer);
}

void EventLoop::run()
{
    runUntil(Clock::time_point::max());
}

void EventLoop::runFor(std::chrono::milliseconds time)
{
    runUntil(Clock::now() + time);
}

void EventLoop::quit()
{
    post([this] {
        std::lock_guard<std::mutex> const lock{mutex_};
        quitting_ = true;
    });
}

void EventLoop::runUntil(Clock::time_point end)
{
    std::unique_lock<std::mutex> lock{mutex_};
    while (!quitting_)
    {
        Clock::time_point const now{Clock::now()};
        // A timer that is due goes first, so a flood of tasks cannot hold it up.
        auto const timer{std::min_element(
            timers_.begin(), timers_.end(), [](auto const& lhs, auto const& rhs) {
                return lhs.second.next < rhs.second.next;
            })};
        bool const isDue{timer != timers_.end() && timer->second.next <= now};
        Task task{};
        if (isDue && timer->second.interval.count() > 0)
        {
            task               = timer->second.task;
            timer->second.next = now + timer->second.interval;
        }
        else if (isDue)
        {
            task = std::move(timer->second.task);
            timers_.erase(timer);
        }
        else if (!tasks_.empty())
        {
            task = std::move(tasks_.front());
            tasks_.pop_front();
        }

        if (task)
        {
            lock.unlock();  // a task may add others
            task();
            lock.lock();
        }
        else if (now >= end)
        {
            return;
        }
        else
        {
            Clock::time_point const wake{
                timer == timers_.end() ? end : std::min(end, timer->second.next)};
            if (wake == Clock::time_point::max())
            {
                cv_.wait(lock);
            }
            else
            {
                cv_.wait_until(lock, wake);
            }
        }
    }
}

}  // namespace Engine
}  // namespace ZoneGuardAI

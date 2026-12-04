#pragma once

#include <atomic>
#include <cstdint>
#include <utility>

namespace ModuleFramework
{
class ModuleAccessLock
{
public:
    bool tryAcquireShared() noexcept
    {
        auto current = this->state.load();
        while (!(current & (ModuleFramework::ModuleAccessLock::exclusiveBit
                            | ModuleFramework::ModuleAccessLock::blockedBit)))
        {
            if (current == ModuleFramework::ModuleAccessLock::readerMask)
                return false;
            if (this->state.compare_exchange_weak(current, current + 1))
                return true;
        }
        return false;
    }

    bool tryAcquireExclusive() noexcept
    {
        std::uint32_t expected = 0;
        return this->state.compare_exchange_strong(expected, ModuleFramework::ModuleAccessLock::exclusiveBit);
    }

    void releaseShared() noexcept
    {
        this->state.fetch_sub(1);
    }

    void releaseExclusive() noexcept
    {
        this->state.fetch_and(~ModuleFramework::ModuleAccessLock::exclusiveBit);
    }

    void block() noexcept
    {
        this->state.fetch_or(ModuleFramework::ModuleAccessLock::blockedBit);
    }

private:
    static constexpr std::uint32_t exclusiveBit = 1u << 30;
    static constexpr std::uint32_t blockedBit = 1u << 31;
    static constexpr std::uint32_t readerMask = ModuleFramework::ModuleAccessLock::exclusiveBit - 1;
    std::atomic<std::uint32_t> state{0};
};

class ActiveCall
{
public:
    ActiveCall() noexcept = default;

    explicit ActiveCall(ModuleFramework::ModuleAccessLock& lock) noexcept
        : lock(lock.tryAcquireShared() ? &lock : nullptr)
    {
    }

    ~ActiveCall()
    {
        this->release();
    }

    ActiveCall(const ModuleFramework::ActiveCall&) = delete;
    ModuleFramework::ActiveCall& operator=(const ModuleFramework::ActiveCall&) = delete;

    ActiveCall(ModuleFramework::ActiveCall&& other) noexcept
        : lock(std::exchange(other.lock, nullptr))
    {
    }

    ModuleFramework::ActiveCall& operator=(ModuleFramework::ActiveCall&& other) noexcept
    {
        if (this != &other)
        {
            this->release();
            this->lock = std::exchange(other.lock, nullptr);
        }
        return *this;
    }

    explicit operator bool() const noexcept
    {
        return this->lock != nullptr;
    }

private:
    void release() noexcept
    {
        if (auto* lock = std::exchange(this->lock, nullptr))
            lock->releaseShared();
    }

    ModuleFramework::ModuleAccessLock* lock = nullptr;
};

class ExclusiveAccess
{
public:
    explicit ExclusiveAccess(ModuleFramework::ModuleAccessLock& lock) noexcept
        : lock(lock.tryAcquireExclusive() ? &lock : nullptr)
    {
    }

    ~ExclusiveAccess()
    {
        if (this->lock)
            this->lock->releaseExclusive();
    }

    ExclusiveAccess(const ModuleFramework::ExclusiveAccess&) = delete;
    ModuleFramework::ExclusiveAccess& operator=(const ModuleFramework::ExclusiveAccess&) = delete;

    explicit operator bool() const noexcept
    {
        return this->lock != nullptr;
    }

private:
    ModuleFramework::ModuleAccessLock* lock;
};
}

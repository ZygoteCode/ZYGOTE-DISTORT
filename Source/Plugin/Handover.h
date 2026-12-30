#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace zygote::distort
{
/** Objects the message thread hands to the audio thread. The audio thread reads a pointer once per
    block and never frees anything; an object that has been replaced goes away on the message
    thread, when two more blocks have ended and nobody can be reading it any more. */
template <typename T>
class Handover
{
public:
    /** Message thread. next: what the audio thread uses from its next block on (nullptr: nothing). */
    void set (std::shared_ptr<const T> next)
    {
        now.store (next.get(), std::memory_order_seq_cst);
        const auto done = blocks.load (std::memory_order_seq_cst);
        for (auto& s : shelf)
            if (s.replacedAt == kInUse)
                s.replacedAt = done;
        if (next != nullptr)
            shelf.push_back ({ std::move (next), kInUse });
        tidy();
    }
    /** Message thread, now and then. */
    void tidy()
    {
        const auto done = blocks.load (std::memory_order_acquire);
        shelf.erase (std::remove_if (shelf.begin(), shelf.end(), [done] (const Item& s) { return s.replacedAt != kInUse && done >= s.replacedAt + 2; }), shelf.end());
    }
    /** While the audio thread does not run: frees everything that has been replaced. */
    void tidyAll()
    {
        shelf.erase (std::remove_if (shelf.begin(), shelf.end(), [] (const Item& s) { return s.replacedAt != kInUse; }), shelf.end());
    }

    /** Audio thread, once per block; the pointer is good until blockDone(). */
    [[nodiscard]] const T* get() const noexcept { return now.load (std::memory_order_seq_cst); }
    void blockDone() noexcept { blocks.fetch_add (1, std::memory_order_release); }

private:
    static constexpr auto kInUse = std::numeric_limits<std::uint64_t>::max();
    struct Item
    {
        std::shared_ptr<const T> object;
        std::uint64_t replacedAt;
    };
    std::vector<Item> shelf;
    std::atomic<const T*> now { nullptr };
    std::atomic<std::uint64_t> blocks { 0 };
};

} // namespace zygote::distort

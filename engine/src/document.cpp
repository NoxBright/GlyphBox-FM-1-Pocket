#include "tracker/engine/document.hpp"

#include "tracker/engine/engine.hpp"

#include <algorithm>
#include <cstring>

namespace tracker::engine {

Document::Document(Engine* engine) : song_(std::make_unique<model::Song>()), engine_(engine) {}

bool Document::edit(const model::EditOp& op)
{
    if (!model::isValid(op)) {
        return false;
    }
    // The op must describe the song as it is now; a stale op would make the
    // undo history (and any mirror replay) wrong.
    const auto* current = reinterpret_cast<const std::uint8_t*>(song_.get()) + op.offset;
    if (std::memcmp(current, op.before.data(), op.length) != 0) {
        return false;
    }
    model::apply(*song_, op);
    ++editsMade_;
    if (engine_ != nullptr) {
        overflow_.push_back(op);
        flush(); // send right away when there is room
    }
    return true;
}

bool Document::edit(std::span<const model::EditOp> ops)
{
    for (const model::EditOp& op : ops) {
        if (!edit(op)) {
            return false;
        }
    }
    return true;
}

std::size_t Document::replaceSong(const model::Song& target)
{
    const auto* want = reinterpret_cast<const std::uint8_t*>(&target);
    std::size_t ops = 0;
    for (std::size_t offset = 0; offset < sizeof(model::Song); offset += model::EditOp::kMaxBytes) {
        const std::size_t n = std::min(model::EditOp::kMaxBytes, sizeof(model::Song) - offset);
        const auto* have = reinterpret_cast<const std::uint8_t*>(song_.get()) + offset;
        if (std::memcmp(have, want + offset, n) == 0) {
            continue;
        }
        const model::EditOp op =
            model::makeEdit(*song_, static_cast<std::uint32_t>(offset), std::span<const std::uint8_t>(want + offset, n));
        if (edit(op)) {
            ++ops;
        }
    }
    return ops;
}

void Document::flush()
{
    if (engine_ == nullptr) {
        overflow_.clear();
        return;
    }
    while (!overflow_.empty() && engine_->postEdit(overflow_.front())) {
        overflow_.pop_front();
    }
}

} // namespace tracker::engine

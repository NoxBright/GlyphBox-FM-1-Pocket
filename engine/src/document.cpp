#include "tracker/engine/document.hpp"

#include "tracker/engine/engine.hpp"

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

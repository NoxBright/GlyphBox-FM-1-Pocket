#include "tracker/engine/document.hpp"

#include "tracker/engine/engine.hpp"

#include <algorithm>
#include <cstring>

namespace tracker::engine {

Document::Document(Engine* engine) : song_(std::make_unique<model::Song>()), engine_(engine) {}

bool Document::edit(const model::EditOp& op)
{
    if (!applyOp(op)) {
        return false;
    }
    if (groupDepth_ > 0) {
        open_.push_back(op);
    } else {
        pushStep(Step{op}, false);
    }
    return true;
}

bool Document::applyOp(const model::EditOp& op)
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

void Document::pushStep(Step step, bool merge)
{
    if (step.empty()) {
        return;
    }
    redo_.clear();
    historyOps_ += step.size();
    if (merge && !undo_.empty()) {
        undo_.back().insert(undo_.back().end(), step.begin(), step.end());
    } else {
        undo_.push_back(std::move(step));
    }
    while (historyOps_ > kMaxHistoryOps && undo_.size() > 1) {
        historyOps_ -= undo_.front().size();
        undo_.pop_front();
    }
}

void Document::beginGroup(bool merge)
{
    if (groupDepth_++ == 0) {
        open_.clear();
        mergeOpen_ = merge;
    }
}

void Document::endGroup()
{
    if (groupDepth_ > 0 && --groupDepth_ == 0) {
        pushStep(std::move(open_), mergeOpen_);
        open_.clear();
    }
}

bool Document::undo()
{
    if (undo_.empty() || groupDepth_ > 0) {
        return false;
    }
    Step step = std::move(undo_.back());
    undo_.pop_back();
    historyOps_ -= step.size();
    stepTarget_ = step.empty() ? model::EditTarget{} : model::classify(step.front().offset);
    for (auto it = step.rbegin(); it != step.rend(); ++it) {
        applyOp(model::invert(*it)); // cannot fail: history is linear
    }
    redo_.push_back(std::move(step));
    return true;
}

bool Document::redo()
{
    if (redo_.empty() || groupDepth_ > 0) {
        return false;
    }
    Step step = std::move(redo_.back());
    redo_.pop_back();
    stepTarget_ = step.empty() ? model::EditTarget{} : model::classify(step.front().offset);
    for (const model::EditOp& op : step) {
        applyOp(op);
    }
    historyOps_ += step.size();
    undo_.push_back(std::move(step));
    return true;
}

void Document::clearHistory() noexcept
{
    undo_.clear();
    redo_.clear();
    historyOps_ = 0;
    open_.clear();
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
        if (applyOp(op)) {
            ++ops;
        }
    }
    clearHistory();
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

#include "dock-tree.h"
#include <algorithm>
#include <cwchar>
#include <vector>

namespace {
    constexpr int RatioScale = 10000;
    constexpr int MinimumRatio = 1000;
    constexpr int MaximumRatio = RatioScale - MinimumRatio;

    int ExtentToRatio(int first, int available) {
        const auto roundedUp = (static_cast<long long>(RatioScale) * first + available - 1) / available;
        return static_cast<int>(std::clamp<long long>(roundedUp, MinimumRatio, MaximumRatio));
    }
}

std::unique_ptr<DockTree::Node> DockTree::Leaf(DockItem item) {
    auto node = std::make_unique<Node>();
    node->item = item;
    return node;
}

std::unique_ptr<DockTree::Node> DockTree::Split(
    bool horizontal, int ratio, std::unique_ptr<Node> first, std::unique_ptr<Node> second) {
    auto node = std::make_unique<Node>();
    node->split = true;
    node->horizontal = horizontal;
    node->ratio = ratio;
    node->first = std::move(first);
    node->second = std::move(second);
    return node;
}

DockTree::DockTree() {
    Reset(false, { 0, 1, 2 });
}

void DockTree::Reset(bool sourcesRight, const std::array<int, 3>& order, SIZE stockExtents) {
    const DockItem categories[] { DockItem::Genres, DockItem::Artists, DockItem::Albums };
    auto categoryRow = Split(true, 3333, Leaf(categories[order[0]]),
        Split(true, 5000, Leaf(categories[order[1]]), Leaf(categories[order[2]])));
    auto content = Split(false, 2000, std::move(categoryRow), Leaf(DockItem::Tracks));
    if (stockExtents.cy > 0) {
        content->dropSize = DropSize { stockExtents.cy, true };
    }
    root = sourcesRight ? Split(true, 8300, std::move(content), Leaf(DockItem::Sources))
                        : Split(true, 1700, Leaf(DockItem::Sources), std::move(content));
    if (stockExtents.cx > 0) {
        root->dropSize = DropSize { stockExtents.cx, !sourcesRight };
    }
}

bool DockTree::Visible(const Node& node, bool showGenres, bool browseVisible) {
    if (node.split) {
        return Visible(*node.first, showGenres, browseVisible) || Visible(*node.second, showGenres, browseVisible);
    }
    if (node.item == DockItem::Genres) {
        return browseVisible && showGenres;
    }
    if (node.item == DockItem::Artists || node.item == DockItem::Albums) {
        return browseVisible;
    }
    return true;
}

void DockTree::ArrangeNode(Node& node, RECT bounds, bool showGenres, bool browseVisible) {
    node.bounds = bounds;
    if (!node.split) {
        if (!Visible(node, showGenres, browseVisible)) {
            node.bounds = {};
        }
        return;
    }
    bool firstVisible = Visible(*node.first, showGenres, browseVisible);
    bool secondVisible = Visible(*node.second, showGenres, browseVisible);
    if (!firstVisible || !secondVisible) {
        ArrangeNode(*node.first, firstVisible ? bounds : RECT {}, showGenres, browseVisible);
        ArrangeNode(*node.second, secondVisible ? bounds : RECT {}, showGenres, browseVisible);
        return;
    }
    RECT first = bounds, second = bounds;
    const int gap = SplitterGap;
    int extent = node.horizontal ? bounds.right - bounds.left : bounds.bottom - bounds.top;
    int available = std::max(0, extent - gap);
    if (node.dropSize && available > 0) {
        // Resolve the size after removing the old pane, when the target's final bounds are known.
        const auto drop = *node.dropSize;
        const int minimum = std::min(available / 2, node.horizontal ? 80 : 48);
        const int desired = std::min(drop.extent, available - minimum);
        const int firstExtent = drop.first ? desired : available - desired;
        node.ratio = ExtentToRatio(firstExtent, available);
        node.dropSize.reset();
    }
    int position = static_cast<int>(static_cast<long long>(available) * node.ratio / RatioScale);
    if (node.horizontal) {
        first.right = first.left + position;
        second.left = std::min<int>(bounds.right, first.right + gap);
    }
    else {
        first.bottom = first.top + position;
        second.top = std::min<int>(bounds.bottom, first.bottom + gap);
    }
    ArrangeNode(*node.first, first, showGenres, browseVisible);
    ArrangeNode(*node.second, second, showGenres, browseVisible);
}

void DockTree::Arrange(RECT bounds, bool showGenres, bool browseVisible) {
    ArrangeNode(*root, bounds, showGenres, browseVisible);
}

DockTree::Node* DockTree::Find(Node* node, DockItem item) {
    if (!node) {
        return nullptr;
    }
    if (!node->split) {
        return node->item == item ? node : nullptr;
    }
    if (auto* found = Find(node->first.get(), item)) {
        return found;
    }
    return Find(node->second.get(), item);
}

const DockTree::Node* DockTree::Find(const Node* node, DockItem item) {
    return Find(const_cast<Node*>(node), item);
}

RECT DockTree::Bounds(DockItem item) const {
    auto* node = Find(root.get(), item);
    return node ? node->bounds : RECT {};
}

RECT DockTree::RootBounds() const {
    return root ? root->bounds : RECT {};
}

std::optional<DockItem> DockTree::Hit(POINT point) const {
    for (int i = 0; i < static_cast<int>(DockItem::Count); ++i) {
        auto item = static_cast<DockItem>(i);
        auto bounds = Bounds(item);
        if (PtInRect(&bounds, point)) {
            return item;
        }
    }
    return std::nullopt;
}

std::optional<DockEdge> DockTree::EdgeAt(RECT bounds, POINT point) {
    if (!PtInRect(&bounds, point)) {
        return std::nullopt;
    }
    const int horizontalZone = std::min(24L, (bounds.right - bounds.left) / 4);
    const int verticalZone = std::min(24L, (bounds.bottom - bounds.top) / 4);
    const int distances[] { point.x - bounds.left, bounds.right - 1 - point.x,
        point.y - bounds.top, bounds.bottom - 1 - point.y };
    std::optional<DockEdge> edge;
    int nearest = 24;
    for (int i = 0; i < 4; ++i) {
        if (distances[i] < (i < 2 ? horizontalZone : verticalZone) && distances[i] < nearest) {
            edge = static_cast<DockEdge>(i);
            nearest = distances[i];
        }
    }
    return edge;
}

std::unique_ptr<DockTree::Node> DockTree::Take(std::unique_ptr<Node>& node, DockItem item) {
    if (!node) {
        return {};
    }
    if (!node->split) {
        return node->item == item ? std::move(node) : nullptr;
    }
    auto result = Take(node->first, item);
    if (!result) {
        result = Take(node->second, item);
    }
    if (result && (!node->first || !node->second)) {
        node = node->first ? std::move(node->first) : std::move(node->second);
    }
    return result;
}

std::unique_ptr<DockTree::Node> DockTree::SplitForDrop(DockEdge edge, SIZE originalSize, int defaultShare,
    std::unique_ptr<Node> leaf, std::unique_ptr<Node> target) {
    const bool horizontal = edge == DockEdge::Left || edge == DockEdge::Right;
    const bool before = edge == DockEdge::Left || edge == DockEdge::Top;
    const int extent = horizontal ? originalSize.cx : originalSize.cy;
    auto split = before ? Split(horizontal, defaultShare, std::move(leaf), std::move(target))
                        : Split(horizontal, RatioScale - defaultShare, std::move(target), std::move(leaf));
    if (extent > 0) {
        split->dropSize = DropSize { extent, before };
    }
    return split;
}

bool DockTree::Insert(std::unique_ptr<Node>& node, DockItem target, DockEdge edge, SIZE originalSize,
    std::unique_ptr<Node>& leaf) {
    if (!node) {
        return false;
    }
    if (node->split) {
        return Insert(node->first, target, edge, originalSize, leaf) ||
            Insert(node->second, target, edge, originalSize, leaf);
    }
    if (node->item != target) {
        return false;
    }
    node = SplitForDrop(edge, originalSize, 5000, std::move(leaf), std::move(node));
    return true;
}

bool DockTree::ReorderSplit(Node& node, DockItem item, DockItem target, DockEdge edge) {
    if (!node.split || IsRectEmpty(&node.bounds)) {
        return false;
    }
    const bool horizontal = edge == DockEdge::Left || edge == DockEdge::Right;
    if (node.horizontal == horizontal) {
        // Flatten the splits along this axis. A perpendicular split travels as one unit.
        struct Pane {
            std::unique_ptr<Node>* slot;
            int extent;
        };
        std::vector<Pane> panes;
        auto collect = [&](auto&& self, std::unique_ptr<Node>& part) -> void {
            if (IsRectEmpty(&part->bounds)) {
                return;
            }
            if (part->split && part->horizontal == horizontal) {
                self(self, part->first);
                self(self, part->second);
                return;
            }
            const auto& bounds = part->bounds;
            panes.push_back({ &part, horizontal ? bounds.right - bounds.left : bounds.bottom - bounds.top });
        };
        collect(collect, node.first);
        collect(collect, node.second);
        auto find = [&](DockItem wanted) {
            return std::find_if(panes.begin(), panes.end(), [wanted](const Pane& pane) {
                return !(*pane.slot)->split && (*pane.slot)->item == wanted;
            });
        };
        const auto from = find(item);
        const auto to = find(target);
        if (from != panes.end() && to != panes.end()) {
            const auto insertion = to + (edge == DockEdge::Right || edge == DockEdge::Bottom);
            auto moving = std::move(*from->slot);
            const int extent = from->extent;
            auto destination = from;
            if (from < insertion) {
                for (; destination + 1 < insertion; ++destination) {
                    *destination->slot = std::move(*(destination + 1)->slot);
                    destination->extent = (destination + 1)->extent;
                }
            }
            else {
                for (; destination > insertion; --destination) {
                    *destination->slot = std::move(*(destination - 1)->slot);
                    destination->extent = (destination - 1)->extent;
                }
            }
            *destination->slot = std::move(moving);
            destination->extent = extent;

            auto next = panes.begin();
            auto fit = [&](auto&& self, Node& part) -> int {
                if (IsRectEmpty(&part.bounds)) {
                    return 0;
                }
                if (!part.split || part.horizontal != horizontal) {
                    return (next++)->extent;
                }
                const int first = self(self, *part.first);
                const int second = self(self, *part.second);
                if (first && second) {
                    part.ratio = ExtentToRatio(first, first + second);
                    return first + second + SplitterGap;
                }
                return first + second;
            };
            fit(fit, node);
            return true;
        }
    }
    return ReorderSplit(*node.first, item, target, edge) || ReorderSplit(*node.second, item, target, edge);
}

bool DockTree::Move(DockItem item, DockItem target, DockEdge edge, SIZE originalSize) {
    if (item == target || !Contains(target)) {
        return false;
    }
    if (ReorderSplit(*root, item, target, edge)) {
        return true;
    }
    auto leaf = Take(root, item);
    if (!leaf) {
        leaf = Leaf(item);
    }
    return Insert(root, target, edge, originalSize, leaf);
}

bool DockTree::MoveToRoot(DockItem item, DockEdge edge, SIZE originalSize) {
    if (item == DockItem::Tracks) {
        return false;
    }
    auto leaf = Take(root, item);
    if (!leaf) {
        leaf = Leaf(item);
    }
    root = SplitForDrop(edge, originalSize, 3000, std::move(leaf), std::move(root));
    return true;
}

bool DockTree::Contains(DockItem item) const {
    return Find(root.get(), item) != nullptr;
}
bool DockTree::Remove(DockItem item) {
    return item != DockItem::Tracks && !!Take(root, item);
}

bool DockTree::Resize(Node& node, POINT point, POINT delta) {
    if (!node.split) {
        return false;
    }
    if (Resize(*node.first, point, delta) || Resize(*node.second, point, delta)) {
        return true;
    }
    RECT a = node.first->bounds, b = node.second->bounds;
    if (IsRectEmpty(&a) || IsRectEmpty(&b)) {
        return false;
    }
    RECT gap = node.horizontal ? RECT { a.right - 2, node.bounds.top, b.left + 2, node.bounds.bottom }
                               : RECT { node.bounds.left, a.bottom - 2, node.bounds.right, b.top + 2 };
    if (!PtInRect(&gap, point)) {
        return false;
    }
    int extent = node.horizontal ? node.bounds.right - node.bounds.left : node.bounds.bottom - node.bounds.top;
    if (extent <= 0) {
        return false;
    }
    node.ratio = std::clamp(node.ratio + int(node.horizontal ? delta.x : delta.y) * 10000 / extent, 1000, 9000);
    return true;
}

int DockTree::ResizeDirectionAt(POINT point) const {
    auto find = [&](auto&& self, const Node* node) -> int {
        if (!node || !node->split) {
            return 0;
        }
        if (int result = self(self, node->first.get())) {
            return result;
        }
        if (int result = self(self, node->second.get())) {
            return result;
        }
        RECT a = node->first->bounds, b = node->second->bounds;
        if (IsRectEmpty(&a) || IsRectEmpty(&b)) {
            return 0;
        }
        RECT gap = node->horizontal ? RECT { a.right - 2, node->bounds.top, b.left + 2, node->bounds.bottom }
                                    : RECT { node->bounds.left, a.bottom - 2, node->bounds.right, b.top + 2 };
        return PtInRect(&gap, point) ? (node->horizontal ? 1 : 2) : 0;
    };
    return find(find, root.get());
}

bool DockTree::ResizeAt(POINT point, POINT delta) {
    return Resize(*root, point, delta);
}

void DockTree::Write(const Node& node, std::wstring& output) {
    if (!node.split) {
        output += std::to_wstring(static_cast<int>(node.item));
        return;
    }
    output += node.horizontal ? L"H" : L"V";
    output += std::to_wstring(node.ratio) + L"(";
    Write(*node.first, output);
    output += L",";
    Write(*node.second, output);
    output += L")";
}

std::wstring DockTree::Serialize() const {
    std::wstring output;
    Write(*root, output);
    return output;
}

std::unique_ptr<DockTree::Node> DockTree::Read(
    const std::wstring& text, size_t& offset, std::array<bool, 7>& seen, int depth) {
    if (offset >= text.size() || depth > 7) {
        return {};
    }
    wchar_t token = text[offset++];
    if (token >= L'0' && token <= L'6') {
        int id = token - L'0';
        if (seen[id]) {
            return {};
        }
        seen[id] = true;
        return Leaf(static_cast<DockItem>(id));
    }
    if (token != L'H' && token != L'V') {
        return {};
    }
    int ratio = 0, digits = 0;
    while (offset < text.size() && text[offset] >= L'0' && text[offset] <= L'9' && digits < 5) {
        ratio = ratio * 10 + text[offset++] - L'0';
        ++digits;
    }
    if (!digits || ratio < MinimumRatio || ratio > MaximumRatio || offset >= text.size() || text[offset++] != L'(') {
        return {};
    }
    auto first = Read(text, offset, seen, depth + 1);
    if (!first || offset >= text.size() || text[offset++] != L',') {
        return {};
    }
    auto second = Read(text, offset, seen, depth + 1);
    if (!second || offset >= text.size() || text[offset++] != L')') {
        return {};
    }
    return Split(token == L'H', ratio, std::move(first), std::move(second));
}

bool DockTree::Deserialize(const std::wstring& text) {
    std::array<bool, 7> seen {};
    size_t offset = 0;
    auto value = Read(text, offset, seen, 0);
    if (!value || offset != text.size() || !seen[4]) {
        return false;
    }
    root = std::move(value);
    return true;
}

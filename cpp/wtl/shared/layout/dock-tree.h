#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <bitset>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace wtl {
    enum class DockEdge { Left, Right, Top, Bottom };
    enum class ResizeAxis { None, Horizontal, Vertical };

    // Pane IDs are persisted by ordinal. Keep existing values stable when adding panes.
    // The anchor must remain in the tree, even if every other pane is floating.
    template<class Pane, Pane Anchor, size_t PaneCount> class DockTree {
    public:
        static constexpr int SplitterGap = 4;
        static_assert(static_cast<size_t>(Anchor) < PaneCount, "The anchor must be a valid pane ID");
        using HiddenPanes = std::bitset<PaneCount>;

        void Arrange(RECT bounds, const HiddenPanes& hidden = {}) { ArrangeNode(*root, bounds, hidden); }

        RECT Bounds(Pane item) const {
            auto* node = Find(root.get(), item);

            return node ? node->bounds : RECT {};
        }

        RECT RootBounds() const { return root ? root->bounds : RECT {}; }

        std::optional<Pane> Hit(POINT point) const {
            for (int i = 0; i < static_cast<int>(PaneCount); ++i) {
                auto item = static_cast<Pane>(i);
                auto bounds = Bounds(item);

                if (PtInRect(&bounds, point)) {
                    return item;
                }
            }

            return std::nullopt;
        }

        static std::optional<DockEdge> EdgeAt(RECT bounds, POINT point) {
            if (!PtInRect(&bounds, point)) {
                return std::nullopt;
            }

            const int horizontalZone = std::min<LONG>(MaxEdgeZone, (bounds.right - bounds.left) / 4);
            const int verticalZone = std::min<LONG>(MaxEdgeZone, (bounds.bottom - bounds.top) / 4);
            const int distances[] { point.x - bounds.left, bounds.right - 1 - point.x, point.y - bounds.top,
                bounds.bottom - 1 - point.y };
            std::optional<DockEdge> edge;
            int nearest = MaxEdgeZone;

            for (int i = 0; i < 4; ++i) {
                if (distances[i] < (i < 2 ? horizontalZone : verticalZone) && distances[i] < nearest) {
                    edge = static_cast<DockEdge>(i);
                    nearest = distances[i];
                }
            }

            return edge;
        }

        bool Move(Pane item, Pane target, DockEdge edge, SIZE originalSize = {}) {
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

        bool MoveToRoot(Pane item, DockEdge edge, SIZE originalSize = {}) {
            if (item == Anchor) {
                return false;
            }

            auto leaf = Take(root, item);

            if (!leaf) {
                leaf = Leaf(item);
            }

            root = SplitForDrop(edge, originalSize, RootDropShare, std::move(leaf), std::move(root));

            return true;
        }

        bool Contains(Pane item) const { return Find(root.get(), item) != nullptr; }

        bool Remove(Pane item) { return item != Anchor && !!Take(root, item); }

        bool ResizeAt(POINT point, POINT delta) {
            auto* split = SplitterAt(root.get(), point);

            if (!split) {
                return false;
            }

            const RECT& bounds = split->bounds;
            const int extent = split->horizontal ? bounds.right - bounds.left : bounds.bottom - bounds.top;

            if (extent <= 0) {
                return false;
            }

            const int movement = split->horizontal ? delta.x : delta.y;
            const int adjustment = static_cast<int>(static_cast<long long>(movement) * RatioScale / extent);
            split->ratio = std::clamp(split->ratio + adjustment, MinimumRatio, MaximumRatio);
            return true;
        }

        ResizeAxis ResizeDirectionAt(POINT point) const {
            const auto* split = SplitterAt(root.get(), point);

            if (!split) {
                return ResizeAxis::None;
            }

            return split->horizontal ? ResizeAxis::Horizontal : ResizeAxis::Vertical;
        }

        std::wstring Serialize() const {
            std::wstring output;
            Write(*root, output);

            return output;
        }

        bool Deserialize(const std::wstring& text) {
            std::array<bool, PaneCount> seen {};
            size_t offset = 0;
            auto value = Read(text, offset, seen, 0);

            if (!value || offset != text.size() || !seen[static_cast<size_t>(Anchor)]) {
                return false;
            }

            root = std::move(value);

            return true;
        }

    protected:
        // Stored ratios are ten-thousandths of the space left after the splitter.
        static constexpr int RatioScale = 10000;
        static constexpr int EqualShare = RatioScale / 2;
        static constexpr int RootDropShare = 3 * RatioScale / 10;

        struct DropSize {
            int extent;
            bool first;
        };

        struct Node {
            Pane item = Anchor;
            bool split = false, horizontal = true;
            int ratio = EqualShare;
            std::optional<DropSize> dropSize;
            RECT bounds {};
            std::unique_ptr<Node> first, second;
        };

        static std::unique_ptr<Node> Leaf(Pane item) {
            auto node = std::make_unique<Node>();
            node->item = item;

            return node;
        }

        static std::unique_ptr<Node> Split(
            bool horizontal, int ratio, std::unique_ptr<Node> first, std::unique_ptr<Node> second) {
            auto node = std::make_unique<Node>();
            node->split = true;
            node->horizontal = horizontal;
            node->ratio = ratio;
            node->first = std::move(first);
            node->second = std::move(second);

            return node;
        }

        std::unique_ptr<Node> root = Leaf(Anchor);

    private:
        static constexpr int MaxEdgeZone = 24;
        static constexpr int MinPaneWidth = 80;
        static constexpr int MinPaneHeight = 48;
        static constexpr int SplitterHitPadding = 2;
        static constexpr int MinimumRatio = RatioScale / 10;
        static constexpr int MaximumRatio = RatioScale - MinimumRatio;

        static int ExtentToRatio(int first, int available) {
            const auto roundedUp = (static_cast<long long>(RatioScale) * first + available - 1) / available;

            return static_cast<int>(std::clamp<long long>(roundedUp, MinimumRatio, MaximumRatio));
        }

        // Collapse an empty subtree without losing its split ratios.
        static bool Visible(const Node& node, const HiddenPanes& hidden) {
            if (node.split) {
                return Visible(*node.first, hidden) || Visible(*node.second, hidden);
            }

            return !hidden.test(static_cast<size_t>(node.item));
        }

        static void ArrangeNode(Node& node, RECT bounds, const HiddenPanes& hidden) {
            node.bounds = bounds;

            if (!node.split) {
                if (!Visible(node, hidden)) {
                    node.bounds = {};
                }

                return;
            }

            bool firstVisible = Visible(*node.first, hidden);
            bool secondVisible = Visible(*node.second, hidden);

            if (!firstVisible || !secondVisible) {
                ArrangeNode(*node.first, firstVisible ? bounds : RECT {}, hidden);
                ArrangeNode(*node.second, secondVisible ? bounds : RECT {}, hidden);
                return;
            }

            RECT first = bounds, second = bounds;
            const int gap = SplitterGap;
            int extent = node.horizontal ? bounds.right - bounds.left : bounds.bottom - bounds.top;
            int available = std::max(0, extent - gap);

            if (node.dropSize && available > 0) {
                // Resolve the size after removing the old pane, when the target's final bounds are known.
                const auto drop = *node.dropSize;
                const int minimum = std::min(available / 2, node.horizontal ? MinPaneWidth : MinPaneHeight);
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

            ArrangeNode(*node.first, first, hidden);
            ArrangeNode(*node.second, second, hidden);
        }

        static Node* Find(Node* node, Pane item) {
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

        static const Node* Find(const Node* node, Pane item) { return Find(const_cast<Node*>(node), item); }

        static std::unique_ptr<Node> Take(std::unique_ptr<Node>& node, Pane item) {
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

        static std::unique_ptr<Node> SplitForDrop(DockEdge edge, SIZE originalSize, int defaultShare,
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

        static bool Insert(
            std::unique_ptr<Node>& node, Pane target, DockEdge edge, SIZE originalSize, std::unique_ptr<Node>& leaf) {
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

            node = SplitForDrop(edge, originalSize, EqualShare, std::move(leaf), std::move(node));

            return true;
        }

        // Reordering neighbors must keep their measured sizes. Removing a leaf
        // and inserting it again would reset the split ratio at the drop target.
        static bool ReorderSplit(Node& node, Pane item, Pane target, DockEdge edge) {
            if (!node.split || IsRectEmpty(&node.bounds)) {
                return false;
            }

            const bool horizontal = edge == DockEdge::Left || edge == DockEdge::Right;

            if (node.horizontal == horizontal) {
                // Flatten the splits along this axis. A perpendicular split travels as one unit.
                struct PaneSlot {
                    std::unique_ptr<Node>* slot;
                    int extent;
                };

                std::vector<PaneSlot> panes;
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
                auto find = [&](Pane wanted) {
                    return std::find_if(panes.begin(), panes.end(), [wanted](const PaneSlot& pane) {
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

        // The resize cursor and drag must agree at intersections. Search the
        // innermost splits first and ignore gaps next to a hidden subtree.
        static Node* SplitterAt(Node* node, POINT point) {
            if (!node || !node->split) {
                return nullptr;
            }

            if (auto* first = SplitterAt(node->first.get(), point)) {
                return first;
            }

            if (auto* second = SplitterAt(node->second.get(), point)) {
                return second;
            }

            const RECT& a = node->first->bounds;
            const RECT& b = node->second->bounds;

            if (IsRectEmpty(&a) || IsRectEmpty(&b)) {
                return nullptr;
            }

            RECT gap = node->bounds;

            if (node->horizontal) {
                gap.left = a.right - SplitterHitPadding;
                gap.right = b.left + SplitterHitPadding;
            }
            else {
                gap.top = a.bottom - SplitterHitPadding;
                gap.bottom = b.top + SplitterHitPadding;
            }

            return PtInRect(&gap, point) ? node : nullptr;
        }

        static void Write(const Node& node, std::wstring& output) {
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

        // Parse into a temporary tree so a malformed saved layout leaves the current tree intact.
        static std::unique_ptr<Node> Read(
            const std::wstring& text, size_t& offset, std::array<bool, PaneCount>& seen, int depth) {
            if (offset >= text.size() || depth >= static_cast<int>(PaneCount)) {
                return {};
            }

            wchar_t token = text[offset++];

            if (token >= L'0' && token <= L'9') {
                size_t id = token - L'0';

                while (offset < text.size() && text[offset] >= L'0' && text[offset] <= L'9') {
                    if (id == 0 || id >= PaneCount) {
                        return {};
                    }

                    id = id * 10 + (text[offset++] - L'0');
                }

                if (id >= PaneCount || seen[id]) {
                    return {};
                }

                seen[id] = true;

                return Leaf(static_cast<Pane>(id));
            }

            if (token != L'H' && token != L'V') {
                return {};
            }

            int ratio = 0, digits = 0;

            while (offset < text.size() && text[offset] >= L'0' && text[offset] <= L'9' && digits < 5) {
                ratio = ratio * 10 + text[offset++] - L'0';
                ++digits;
            }

            if (!digits || ratio < MinimumRatio || ratio > MaximumRatio || offset >= text.size() ||
                text[offset++] != L'(')
            {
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
    };
}

#pragma once
#include <windows.h>
#include <array>
#include <memory>
#include <optional>
#include <string>

enum class DockItem { Sources, Genres, Artists, Albums, Tracks, Equalizer, Playback, Count };
enum class DockEdge { Left, Right, Top, Bottom };

/* A pane is a leaf; each internal node splits its rectangle between two children. */
class DockTree {
public:
    static constexpr int SplitterGap = 4;
    DockTree();
    void Reset(bool sourcesRight, const std::array<int, 3>& order, SIZE stockExtents = {});
    void Arrange(RECT bounds, bool showGenres, bool browseVisible);
    RECT Bounds(DockItem item) const;
    RECT RootBounds() const;
    std::optional<DockItem> Hit(POINT point) const;
    static std::optional<DockEdge> EdgeAt(RECT bounds, POINT point);
    bool Move(DockItem item, DockItem target, DockEdge edge, SIZE originalSize = {});
    bool MoveToRoot(DockItem item, DockEdge edge, SIZE originalSize = {});
    bool Contains(DockItem item) const;
    bool Remove(DockItem item);
    bool ResizeAt(POINT point, POINT delta);
    int ResizeDirectionAt(POINT point) const;
    std::wstring Serialize() const;
    bool Deserialize(const std::wstring& text);

private:
    struct DropSize {
        int extent;
        bool first;
    };
    struct Node {
        DockItem item = DockItem::Tracks;
        bool split = false, horizontal = true;
        int ratio = 5000;
        std::optional<DropSize> dropSize;
        RECT bounds {};
        std::unique_ptr<Node> first, second;
    };
    static std::unique_ptr<Node> Leaf(DockItem item);
    static std::unique_ptr<Node> Split(
        bool horizontal, int ratio, std::unique_ptr<Node> first, std::unique_ptr<Node> second);
    static bool Visible(const Node& node, bool showGenres, bool browseVisible);
    static void ArrangeNode(Node& node, RECT bounds, bool showGenres, bool browseVisible);
    static Node* Find(Node* node, DockItem item);
    static const Node* Find(const Node* node, DockItem item);
    static std::unique_ptr<Node> Take(std::unique_ptr<Node>& node, DockItem item);
    static std::unique_ptr<Node> SplitForDrop(DockEdge edge, SIZE originalSize, int defaultShare,
        std::unique_ptr<Node> leaf, std::unique_ptr<Node> target);
    static bool Insert(std::unique_ptr<Node>& node, DockItem target, DockEdge edge, SIZE originalSize,
        std::unique_ptr<Node>& leaf);
    static bool ReorderSplit(Node& node, DockItem item, DockItem target, DockEdge edge);
    static bool Resize(Node& node, POINT point, POINT delta);
    static void Write(const Node& node, std::wstring& output);
    static std::unique_ptr<Node> Read(const std::wstring& text, size_t& offset, std::array<bool, 7>& seen, int depth);
    std::unique_ptr<Node> root;
};

#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <type_traits>

#include "kiki/ui.hpp"

namespace
{
void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}
struct TestFont final : kiki::Font
{
    kiki::Vec2f Measure(std::string_view text, float size) override
    {
        return {static_cast<float>(text.size()) * 8.f, size};
    }
};

void Frame(kiki::Context& ui)
{
    ui.BeginFrame({640, 480}, 1.f / 60.f);
    ui.EndFrame();
}
class DestroySelf final : public kiki::Widget
{
public:
    kiki::Handle<DestroySelf> handle;
    void Paint(kiki::Context& ui) override
    {
        Check(ui.tree.Destroy(handle), "Destroy during painting failed");
        Check(ui.tree.Find(handle) == nullptr, "Destroyed widget can still be accessed during dispatch");
    }
};

void TestMutationDuringMeasure()
{
    class AppendSibling final : public kiki::Widget
    {
    public:
        explicit AppendSibling(kiki::Window& panel) : panel_(panel) {}
        kiki::Vec2f Measure(kiki::Context&) override
        {
            for (size_t i = 0; i < 16; ++i) panel_.Add<kiki::Label>("New");
            return {};
        }
        void Paint(kiki::Context&) override {}

    private:
        kiki::Window& panel_;
    };
    TestFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& panel = ui.tree.Get(ui.tree.Create<kiki::Window>("Growth"));
    panel.Add<AppendSibling>(panel);
    panel.Add<kiki::Label>("Old");
    Frame(ui);
    Check(ui.tree.Stats().measured == 3, "Measurement escaped its initial child range");
    Frame(ui);
    Check(ui.tree.Stats().measured == 17, "Measuring a sibling cleared the parent invalidation");
    Check(panel.PreferredSize() == kiki::Vec2f{24, 17 * ui.LineHeight()}, "New siblings missing from layout");
    Frame(ui);
    Check(ui.tree.Stats().measured == 0, "Deferred measurement did not settle");
}

void TestLifetime()
{
    std::optional<kiki::Tree> storage;
    const auto old = storage.emplace().Create<kiki::Window>("Old");
    storage.emplace().Create<kiki::Button>("New");
    Check(!storage->Find(old), "Recreating a tree revived a stale handle");
    kiki::Tree tree, other;
    auto window = tree.Create<kiki::Window>("Window");
    auto row = tree.Get(window).Add<kiki::Row>();
    auto button = tree.Get(row).Add<kiki::Button>("Click");
    auto& ref = tree.Get(button);
    for (int i = 0; i < 100; ++i) tree.Get(row).Add<kiki::Checkbox>("Check");
    Check(tree.Find(button) == &ref, "Growing tree moved a widget");
    Check(other.Find(button) == nullptr, "Foreign handle matched another tree");
    Check(tree.Destroy(button), "Initial destruction failed");
    auto reused = tree.Get(row).Add<kiki::Button>("Click");
    Check(!tree.Destroy(button) && tree.Find(reused), "Stale handle affected replacement");
    tree.Destroy(window);
    Check(!tree.Find(row) && !tree.Find(reused), "Destroying a window left descendants accessible");
}
void TestLayout()
{
    TestFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& tree = ui.tree;
    auto window = tree.Create<kiki::Window>("Layout");
    auto& panel = tree.Get(window);
    auto row = panel.Add<kiki::Row>();
    auto label = tree.Get(row).Add<kiki::Label>("Item");
    panel.Add<kiki::Button>("Item");
    Frame(ui);
    Check(tree.Stats().measured == 4 && tree.Stats().painted == 4, "Unexpected initial measurement");
    Frame(ui);
    Check(tree.Stats().measured == 0, "Unchanged tree was remeasured");
    tree.Get(label).SetLabel("Longer");
    Frame(ui);
    Check(tree.Stats().measured == 3, "Invalidation leaked across branches");
    tree.Get(row).SetVisible(false);
    Frame(ui);
    Check(tree.Stats().painted == 2, "Hidden subtree was painted");
    auto& grid = tree.Get(panel.Add<kiki::Grid>(std::vector{1.f, 2.f}));
    grid.Add<kiki::Label>("AB");
    grid.Add<kiki::Label>("CD");
    grid.Add<kiki::Label>("EF");
    Frame(ui);
    Check(grid.PreferredSize() == kiki::Vec2f{48, 2 * ui.LineHeight()}, "Incorrect weighted grid measurement");
    auto self = panel.Add<DestroySelf>();
    tree.Get(self).handle = self;
    Frame(ui);
    Check(tree.Find(self) == nullptr, "Retired widget remained accessible");
}

void TestList()
{
    TestFont font;
    size_t seen = 0;
    kiki::Context ui;
    ui.SetFont(font);
    auto window = ui.tree.Create<kiki::Window>("List");
    ui.tree.Get(window).Add<kiki::VirtualList>(
        "Items",
        10000,
        kiki::Vec2f{160, 100},
        25.f,
        [&](kiki::Context& context, size_t)
        {
            ++seen;
            context.Text("Item");
        });
    Frame(ui);
    Check(seen > 0 && seen <= 5, "List traversed rows beyond the viewport");
}

void TestValues()
{
    static_assert(!std::is_convertible_v<kiki::Handle<kiki::Slider<double>>, kiki::Handle<kiki::Slider<float>>>);
    static_assert(!kiki::SliderValue<bool>);
    kiki::Slider<uint64_t> number("Number");
    constexpr auto max = std::numeric_limits<uint64_t>::max();
    bool notified = false;
    number.OnEdit([&](const auto&) { notified = true; });
    number.SetRange({.min = max - 4, .max = max});
    number.SetValue(max - 1);
    Check(number.Value() == max - 1 && !notified, "Programmatic edit lost precision or generated an event");
    bool invalid = false;
    try
    {
        number.SetRange({.min = 10, .max = 1});
    }
    catch (const std::invalid_argument&)
    {
        invalid = true;
    }
    Check(invalid, "Invalid range accepted");
}
}  // namespace
void TestTree()
{
    TestLifetime();
    TestMutationDuringMeasure();
    TestLayout();
    TestList();
    TestValues();
}

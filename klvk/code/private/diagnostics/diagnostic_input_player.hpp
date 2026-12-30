#pragma once

#include "klvk/run_config.hpp"

namespace klvk
{

class Window;

class DiagnosticInputPlayer
{
public:
    explicit DiagnosticInputPlayer(Window& window, std::optional<edt::Vec2f> initial_cursor_position = std::nullopt);

    void Apply(const InputEvent& input);
    void Finish();

private:
    void ApplyModifier(Key key);

    Window& window_;
};

}  // namespace klvk

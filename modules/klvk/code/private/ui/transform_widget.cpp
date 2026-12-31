#include "klvk/ui/transform_widget.hpp"

#include <kiki/ui.hpp>

#include "klvk/ui/simple_type_widget.hpp"

namespace klvk
{

void TransformWidget(kiki::Context& ui, edt::Transform& transform)
{
    if (!ui.Header("Transform")) return;
    ui.PushId("Transform");

    SimpleTypeWidget(ui, "translation", transform.translation);
    SimpleTypeWidget(ui, "yaw", transform.rotation.yaw);
    SimpleTypeWidget(ui, "pitch", transform.rotation.pitch);
    SimpleTypeWidget(ui, "roll", transform.rotation.roll);
    SimpleTypeWidget(ui, "scale", transform.scale);
    ui.PopId();
}
}  // namespace klvk

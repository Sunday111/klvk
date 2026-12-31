#include "klvk/camera/camera_3d.hpp"

#include <kiki/ui.hpp>

#include "klvk/reflection/matrix_reflect.hpp"  // IWYU pragma: keep
#include "klvk/ui/simple_type_widget.hpp"

namespace klvk
{

bool Camera3d::Widget(kiki::Context& ui)
{
    if (!ui.Header("Camera")) return false;
    ui.PushId("Camera");

    bool update_view = false;
    update_view |= SimpleTypeWidget(ui, "eye", eye_);
    update_view |= SimpleTypeWidget(ui, "yaw", rotation_.yaw);
    update_view |= SimpleTypeWidget(ui, "pitch", rotation_.pitch);
    update_view |= SimpleTypeWidget(ui, "roll", rotation_.roll);

    if (update_view) view_cache_.reset();

    const auto& axes = GetViewCache();
    SimpleTypeWidget(ui, "forward", axes.forward);
    SimpleTypeWidget(ui, "right", axes.right);
    SimpleTypeWidget(ui, "up", axes.up);

    ui.Separator();
    bool update_projection = false;
    update_projection |= SimpleTypeWidget(ui, "near", near_);
    update_projection |= SimpleTypeWidget(ui, "far", far_);
    update_projection |= SimpleTypeWidget(ui, "fov", fov_);
    ui.PopId();
    return update_view || update_projection;
}

}  // namespace klvk

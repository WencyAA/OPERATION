// surface_patch.hpp: abstraction for segmented surface and bounds

#pragma once

#include <string>
#include <vector>

#include <Eigen/Dense>
#include <Eigen/Geometry>
#include <rclcpp/rclcpp.hpp>

namespace grasp_tracker
{

enum class BoundsType { Rect, Ellipse, Polygon };

struct FrameRef {
    std::string frame_id;
    rclcpp::Time stamp;
};

// In patch frame P: the plane is z=0, +Z_P is suction approach direction
struct SurfacePatch {
    Eigen::Isometry3f F_T_P = Eigen::Isometry3f::Identity();
    FrameRef frame;

    BoundsType bounds_type = BoundsType::Rect;
    Eigen::AlignedBox2f rect_uv;           // [min_u,max_u] x [min_v,max_v]
    std::vector<Eigen::Vector2f> poly_uv;  // CCW polygon

    float roughness = -1.f;    // std dev of z around plane (m)
    float curvature = -1.f;    // mean curvature proxy
    float confidence = 1.f;    // 0..1

    Eigen::Vector2f center_uv() const {
        if (bounds_type == BoundsType::Rect) {
            return 0.5f * (rect_uv.min() + rect_uv.max());
        } else if (!poly_uv.empty()) {
            Eigen::Vector2f c(0.f, 0.f);
            for (const auto &p : poly_uv) c += p;
            return c / static_cast<float>(poly_uv.size());
        }
        return Eigen::Vector2f::Zero();
    }
};

} // namespace grasp_tracker


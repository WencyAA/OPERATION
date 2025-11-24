// fp_tracker.hpp: FoundationPose latching and axes publishing helpers

#pragma once

#include <optional>
#include <string>

#include <Eigen/Dense>
#include <visualization_msgs/msg/marker.hpp>
#include <visualization_msgs/msg/marker_array.hpp>
#include <rclcpp/rclcpp.hpp>

#include <detection_6d_foundationpose/mesh_loader.hpp>

namespace grasp_tracker
{

struct FpLatch
{
    std::optional<Eigen::Matrix4f> last_register_pose;
    std::string last_register_class_id;
    rclcpp::Time last_register_stamp{0,0,RCL_ROS_TIME};
};

class FpViz
{
public:
    FpViz(const rclcpp::Publisher<visualization_msgs::msg::Marker>::SharedPtr &marker_pub,
          const rclcpp::Publisher<visualization_msgs::msg::MarkerArray>::SharedPtr &axes_pub)
        : fp_marker_pub_(marker_pub), fp_axes_pub_(axes_pub) {}

    void publishFoundationPoseVisualization(const Eigen::Matrix4f &out_pose,
                                            const std_msgs::msg::Header &header,
                                            const std::string &camera_frame,
                                            const std::shared_ptr<detection_6d::BaseMeshLoader> &chosen_loader) const;

private:
    rclcpp::Publisher<visualization_msgs::msg::Marker>::SharedPtr fp_marker_pub_;
    rclcpp::Publisher<visualization_msgs::msg::MarkerArray>::SharedPtr fp_axes_pub_;
};

} // namespace grasp_tracker


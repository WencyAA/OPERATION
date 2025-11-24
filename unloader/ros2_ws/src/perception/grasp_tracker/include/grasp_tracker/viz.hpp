// viz.hpp: RViz markers for candidates/axes

#pragma once

#include <visualization_msgs/msg/marker.hpp>
#include <visualization_msgs/msg/marker_array.hpp>
#include <geometry_msgs/msg/pose_array.hpp>
#include <rclcpp/rclcpp.hpp>

namespace grasp_tracker
{

// Publish simple arrows or spheres for a PoseArray as candidate viz
void publish_candidate_markers(const geometry_msgs::msg::PoseArray &poses,
                               const rclcpp::Publisher<visualization_msgs::msg::MarkerArray>::SharedPtr &pub,
                               const std::string &ns = "grasp_candidates");

} // namespace grasp_tracker


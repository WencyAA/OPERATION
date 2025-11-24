#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <rclcpp/rclcpp.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <moveit/move_group_interface/move_group_interface.h>
#include <moveit_msgs/msg/robot_trajectory.hpp>
#include <moveit/robot_trajectory/robot_trajectory.h>
#include <moveit/trajectory_processing/iterative_time_parameterization.h>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <std_msgs/msg/int32.hpp>
#include <std_srvs/srv/set_bool.hpp>
// TF2
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_listener.h>
#include <geometry_msgs/msg/wrench_stamped.hpp>
#include <array>

#include <mutex>
#include <optional>

// Retreats the end-effector along a short Cartesian path from the current pose.
// Default displacement: +0.03 m in X and +0.10 m in Z (in base frame).
class Retreat : public BT::SyncActionNode {
public:
    Retreat(const std::string& name,
            const BT::NodeConfiguration& config,
            std::shared_ptr<rclcpp::Node> node,
            std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
        : BT::SyncActionNode(name, config), node_(std::move(node)), move_group_(std::move(move_group)),
          logger_(rclcpp::get_logger("retreat"))
    {
        // Initialize TF buffer/listener
        tf_buffer_ = std::make_shared<tf2_ros::Buffer>(node_->get_clock());
        tf_listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_buffer_);
        // Planning scene publisher (reused)
        planning_scene_pub_ = node_->create_publisher<moveit_msgs::msg::PlanningScene>("/planning_scene", 10);
    }

    static BT::PortsList providedPorts() {
        return {
            BT::InputPort<geometry_msgs::msg::Pose>("attached_pose"),
            // Bins and size from InitializeMoveIt
            BT::InputPort<std::vector<geometry_msgs::msg::Pose>>("bins"),
            BT::InputPort<std::array<double,3>>("bin_size")
        };
    }

    BT::NodeStatus tick() override;

private:
    std::shared_ptr<rclcpp::Node> node_;
    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
    rclcpp::Logger logger_;

    // TF for robust link_base -> link_tcp lookups
    std::shared_ptr<tf2_ros::Buffer> tf_buffer_;
    std::shared_ptr<tf2_ros::TransformListener> tf_listener_;
    // Planning scene publisher
    rclcpp::Publisher<moveit_msgs::msg::PlanningScene>::SharedPtr planning_scene_pub_;
};


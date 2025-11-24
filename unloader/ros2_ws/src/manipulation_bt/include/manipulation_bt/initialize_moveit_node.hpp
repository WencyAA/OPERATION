#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <moveit/move_group_interface/move_group_interface.h>
#include <moveit/planning_scene_interface/planning_scene_interface.h>
#include <moveit_msgs/msg/collision_object.hpp>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <shape_msgs/msg/solid_primitive.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <rclcpp/rclcpp.hpp>
#include <tf2/LinearMath/Quaternion.h>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>
#include <moveit_msgs/srv/apply_planning_scene.hpp>
#include <xarm_msgs/srv/set_int16.hpp>
#include <controller_manager_msgs/srv/list_controllers.hpp>
#include <vector>
#include <array>

class InitializeMoveIt : public BT::SyncActionNode {
public:
  InitializeMoveIt(const std::string& name,
                   const BT::NodeConfiguration& config,
                   std::shared_ptr<rclcpp::Node> node,
                   std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(node), move_group_(move_group),
        planning_scene_interface_(std::make_shared<moveit::planning_interface::PlanningSceneInterface>()),
        logger_(rclcpp::get_logger("initialize_moveit")) {
          // Use topic-based planning scene update to avoid service timeouts
          planning_scene_pub_ = node_->create_publisher<moveit_msgs::msg::PlanningScene>("/planning_scene", 10);
          set_ft_sensor_enable_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_ft_sensor_enable");
          set_mode_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_mode");
          set_state_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_state");
          list_controllers_client_ = node_->create_client<controller_manager_msgs::srv::ListControllers>("/controller_manager/list_controllers");
        }

  static BT::PortsList providedPorts() {
    return {
      BT::OutputPort<std::vector<geometry_msgs::msg::Pose>>("bins"),
      BT::OutputPort<std::array<double,3>>("bin_size")
    };
  }

  BT::NodeStatus tick() override;

private:

  std::shared_ptr<rclcpp::Node> node_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  std::shared_ptr<moveit::planning_interface::PlanningSceneInterface> planning_scene_interface_;
  rclcpp::Publisher<moveit_msgs::msg::PlanningScene>::SharedPtr planning_scene_pub_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_ft_sensor_enable_client_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_mode_client_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_state_client_;
  rclcpp::Client<controller_manager_msgs::srv::ListControllers>::SharedPtr list_controllers_client_;
  rclcpp::Logger logger_;
};
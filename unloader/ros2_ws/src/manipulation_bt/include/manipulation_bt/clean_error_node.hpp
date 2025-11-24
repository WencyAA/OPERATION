#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <rclcpp/rclcpp.hpp>
#include <rclcpp_action/rclcpp_action.hpp>
#include <sensor_msgs/msg/joint_state.hpp>
#include <xarm_msgs/srv/call.hpp>
#include <xarm_msgs/srv/set_int16.hpp>
#include <controller_manager_msgs/srv/list_controllers.hpp>

class CleanError : public BT::SyncActionNode
{
public:
  CleanError(
      const std::string &name,
      const BT::NodeConfiguration &config,
      std::shared_ptr<rclcpp::Node> node)
      : BT::SyncActionNode(name, config), node_(node), logger_(rclcpp::get_logger("clean_error")) 
  {
    // Create service clients
    clean_error_client_ = node_->create_client<xarm_msgs::srv::Call>("/xarm/clean_error");
    set_ft_sensor_enable_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_ft_sensor_enable");
    set_mode_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_mode");
    set_state_client_ = node_->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_state");
    list_controllers_client_ = node_->create_client<controller_manager_msgs::srv::ListControllers>("/controller_manager/list_controllers");
  }
  
  ~CleanError() = default;

  static BT::PortsList providedPorts()
  {
    return {};
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  rclcpp::Logger logger_;
  rclcpp::Client<xarm_msgs::srv::Call>::SharedPtr clean_error_client_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_ft_sensor_enable_client_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_mode_client_;
  rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_state_client_;
  rclcpp::Client<controller_manager_msgs::srv::ListControllers>::SharedPtr list_controllers_client_;
}; 
#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <rclcpp/rclcpp.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <moveit/move_group_interface/move_group_interface.h>
#include <moveit_msgs/msg/robot_trajectory.hpp>
#include <moveit/robot_trajectory/robot_trajectory.h>
#include <moveit/trajectory_processing/iterative_time_parameterization.h>
#include <geometry_msgs/msg/wrench_stamped.hpp>
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_listener.h>
#include <std_srvs/srv/set_bool.hpp>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <array>

#include <mutex>
#include <optional>
#include <atomic>
#include <vector>
#include <string>

// Descends along Z from current pose to place height, with FT monitoring to stop on force change.
class DescendToBin : public BT::SyncActionNode {
public:
  DescendToBin(const std::string& name,
               const BT::NodeConfiguration& config,
               std::shared_ptr<rclcpp::Node> node,
               std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(std::move(node)), move_group_(std::move(move_group)),
        logger_(rclcpp::get_logger("descend_to_bin"))
  {
    // Initialize TF buffer/listener for link_base -> link_tcp queries
    tf_buffer_ = std::make_shared<tf2_ros::Buffer>(node_->get_clock());
    tf_listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_buffer_);
    // FT sensor subscription
    ft_sub_ = node_->create_subscription<geometry_msgs::msg::WrenchStamped>(
      "/xarm/uf_ftsensor_ext_states", 10,
      [this](geometry_msgs::msg::WrenchStamped::SharedPtr msg){
        std::lock_guard<std::mutex> lk(ft_mutex_);
        latest_fz_ = msg->wrench.force.z;
      }
    );
    planning_scene_pub_ = node_->create_publisher<moveit_msgs::msg::PlanningScene>("/planning_scene", 10);
    loadObjectLabelsFromParams();
  }

  static BT::PortsList providedPorts() {
    return {
      BT::InputPort<std::string>("object_class"),
      BT::BidirectionalPort<std::vector<int>>("place_counts"),
      BT::BidirectionalPort<int>("place_count"),
      // Bins and bin size from InitializeMoveIt
      BT::InputPort<std::vector<geometry_msgs::msg::Pose>>("bins"),
      BT::InputPort<std::array<double,3>>("bin_size")
    };
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp::Logger logger_;
  // FT monitoring
  rclcpp::Subscription<geometry_msgs::msg::WrenchStamped>::SharedPtr ft_sub_;
  std::mutex ft_mutex_;
  std::optional<double> latest_fz_;
  std::optional<double> prev_fz_;
  std::atomic_bool stop_requested_{false};
  std::atomic_bool exec_in_progress_{false};
  double change_thresh_n_{1.5};
  int attach_detect_streak_{0};
  static constexpr int kAttachRequiredStreak = 3;

  // Gripper control
  rclcpp::Client<std_srvs::srv::SetBool>::SharedPtr gripper_client_;
  bool gripper_available_{false};
  // Planning scene publisher (reused)
  rclcpp::Publisher<moveit_msgs::msg::PlanningScene>::SharedPtr planning_scene_pub_;

  // TF for robust link_base -> link_tcp lookups
  std::shared_ptr<tf2_ros::Buffer> tf_buffer_;
  std::shared_ptr<tf2_ros::TransformListener> tf_listener_;

  // Label ordering for place_counts indexing
  std::vector<std::string> ordered_labels_;
  bool labels_loaded_{false};
  void loadObjectLabelsFromParams();
};


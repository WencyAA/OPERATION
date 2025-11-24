#pragma once

#include <behaviortree_cpp_v3/action_node.h>
#include <rclcpp/rclcpp.hpp>
#include <rclcpp_action/rclcpp_action.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/pose_array.hpp>
#include <geometry_msgs/msg/vector3.hpp>
#include <geometry_msgs/msg/twist_stamped.hpp>
#include <geometry_msgs/msg/wrench_stamped.hpp>
#include <std_msgs/msg/bool.hpp>
#include <std_msgs/msg/int32.hpp>
#include <std_msgs/msg/int8.hpp>
#include <std_srvs/srv/trigger.hpp>
#include <std_srvs/srv/set_bool.hpp>
#include <moveit/move_group_interface/move_group_interface.h>
#include <grasp_tracker/action/track_grasp.hpp>
#include <tf2_ros/transform_listener.h>
#include <tf2_ros/buffer.h>

#include <optional>
#include <mutex>
#include <atomic>
#include <cmath>
#include <algorithm>

class ServoPick : public BT::SyncActionNode {
public:
  using TrackGrasp = grasp_tracker::action::TrackGrasp;
  using GoalHandle = rclcpp_action::ClientGoalHandle<TrackGrasp>;

  ServoPick(const std::string& name,
            const BT::NodeConfiguration& config,
            std::shared_ptr<rclcpp::Node> node,
            std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
      : BT::SyncActionNode(name, config), node_(node), move_group_(move_group),
        logger_(rclcpp::get_logger("servo_pick"))
  {
    client_ = rclcpp_action::create_client<TrackGrasp>(node_, "track_grasp");
    twist_pub_ = node_->create_publisher<geometry_msgs::msg::TwistStamped>("/servo_server/delta_twist_cmds", 10);
    grasp_sub_ = node_->create_subscription<geometry_msgs::msg::PoseStamped>(
      "/target_object/grasp_pose", 10,
      [this](geometry_msgs::msg::PoseStamped::SharedPtr msg){
        std::lock_guard<std::mutex> lk(grasp_mutex_);
        latest_grasp_ = *msg;
      }
    );
    // Initialize servo service clients
		servo_start_client_ = node_->create_client<std_srvs::srv::Trigger>("/servo_server/start_servo");
		servo_stop_client_ = node_->create_client<std_srvs::srv::Trigger>("/servo_server/stop_servo");
    // Monitor MoveIt Servo status (0 = OK, >0 warnings/errors)
    servo_status_sub_ = node_->create_subscription<std_msgs::msg::Int8>(
      "/servo_server/status", 10,
      [this](std_msgs::msg::Int8::SharedPtr msg){
        servo_status_code_.store(static_cast<int>(msg->data), std::memory_order_relaxed);
      }
    );
    // Detect attached by FT: set internal flag; external publisher is optional
    attached_pub_ = node_->create_publisher<std_msgs::msg::Bool>("/target_object/attached", 10);
    ft_sub_ = node_->create_subscription<geometry_msgs::msg::WrenchStamped>(
      "/xarm/uf_ftsensor_ext_states", 10,
      [this](geometry_msgs::msg::WrenchStamped::SharedPtr msg){
        if (! gripper_available_) {
          const double fz = msg->wrench.force.z;
          bool should_attach = false;
          {
            std::lock_guard<std::mutex> lk(ft_mutex_);
            latest_fz_ = fz;
            if (prev_fz_.has_value()) {
              const double delta_fz = fz - *prev_fz_;
              const bool is_above_threshold = delta_fz < -attach_thresh_n_;
              if (is_above_threshold) {
                attach_detect_streak_ = std::min(attach_detect_streak_ + 1, kAttachRequiredStreak);
              } else {
                attach_detect_streak_ = 0;
              }
              if (attach_detect_streak_ >= kAttachRequiredStreak && !attached_.load(std::memory_order_relaxed)) {
                should_attach = true;
              }
            } else {
              attach_detect_streak_ = 0;
            }
          }
          if (should_attach) {
            attached_.store(true, std::memory_order_relaxed);
            std_msgs::msg::Bool b; b.data = true;
            attached_pub_->publish(b);
          }
        }
      }
    );

    // Suction analog monitor: succeed if any value exceeds threshold once
    suction_sub_ = node_->create_subscription<std_msgs::msg::Int32>(
      "/suction_cup_analog_value", 10,
      [this](std_msgs::msg::Int32::SharedPtr msg){
        if (msg->data > suction_success_threshold_) {
          attached_.store(true, std::memory_order_relaxed);
          std_msgs::msg::Bool b; b.data = true;
          attached_pub_->publish(b);
        }
      }
    );

    // TF buffer and listener for fast frame lookups
    tf_buffer_ = std::make_shared<tf2_ros::Buffer>(node_->get_clock());
    tf_listener_ = std::make_shared<tf2_ros::TransformListener>(*tf_buffer_, node_, false);
  }

  static BT::PortsList providedPorts() {
    return {
      BT::InputPort<int>("pose_index"),
      BT::InputPort<geometry_msgs::msg::PoseArray>("poses"),
      BT::OutputPort<geometry_msgs::msg::Pose>("attached_pose")
    };
  }

  BT::NodeStatus tick() override;

private:
  std::shared_ptr<rclcpp::Node> node_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp_action::Client<TrackGrasp>::SharedPtr client_;
  rclcpp::Client<std_srvs::srv::Trigger>::SharedPtr servo_start_client_;
  rclcpp::Client<std_srvs::srv::Trigger>::SharedPtr servo_stop_client_;
  rclcpp::Client<std_srvs::srv::SetBool>::SharedPtr gripper_client_;
  bool gripper_available_{false};
  rclcpp::Publisher<geometry_msgs::msg::TwistStamped>::SharedPtr twist_pub_;
  rclcpp::Subscription<geometry_msgs::msg::PoseStamped>::SharedPtr grasp_sub_;
  rclcpp::Subscription<geometry_msgs::msg::WrenchStamped>::SharedPtr ft_sub_;
  rclcpp::Subscription<std_msgs::msg::Int32>::SharedPtr suction_sub_;
  rclcpp::Subscription<std_msgs::msg::Int8>::SharedPtr servo_status_sub_;
  rclcpp::Publisher<std_msgs::msg::Bool>::SharedPtr attached_pub_;
  std::optional<geometry_msgs::msg::PoseStamped> latest_grasp_;
  std::mutex grasp_mutex_;
  std::atomic_bool attached_{false};
  std::atomic<int> servo_status_code_{0};
  // Baseline force captured at the start of execution
  std::optional<double> prev_fz_;
  // Latest force reading from the FT sensor
  std::optional<double> latest_fz_;
  std::mutex ft_mutex_;
  double attach_thresh_n_{2};
  int attach_detect_streak_{0};
  static constexpr int kAttachRequiredStreak = 3;
  // Suction success threshold; if analog value > threshold once, report attached
  int suction_success_threshold_{100};
  rclcpp::Logger logger_;
  // TF2 utilities
  std::shared_ptr<tf2_ros::Buffer> tf_buffer_;
  std::shared_ptr<tf2_ros::TransformListener> tf_listener_;
};
#ifndef MANIPULATION_BT__DESCEND_TO_BIN_NODE_HPP_
#define MANIPULATION_BT__DESCEND_TO_BIN_NODE_HPP_

#include <rclcpp/rclcpp.hpp>
#include <behaviortree_cpp_v3/action_node.h>
#include <moveit/move_group_interface/move_group_interface.h>
#include <moveit/planning_scene_interface/planning_scene_interface.h>
#include <moveit/robot_trajectory/robot_trajectory.h>
#include <moveit/trajectory_processing/iterative_time_parameterization.h>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/wrench_stamped.hpp>
#include <std_srvs/srv/set_bool.hpp>
#include <tf2_ros/buffer.h>
#include <atomic>
#include <mutex>
#include <optional>
#include <memory>
#include <vector>
#include <string>
#include <set>
#include <map>
#include <move_program_interfaces/msg/placement_event.hpp>

namespace manipulation_bt
{

class DescendToBin : public BT::StatefulActionNode
{
public:
  DescendToBin(
    const std::string& name,
    const BT::NodeConfiguration& config,
    std::shared_ptr<rclcpp::Node> node,
    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group);

  static BT::PortsList providedPorts()
  {
    return {
      BT::InputPort<std::vector<geometry_msgs::msg::Pose>>("bins"),
      BT::InputPort<std::array<double,3>>("bin_size"),
      BT::InputPort<std::string>("object_class"),
      BT::InputPort<std::vector<int>>("place_counts"),
      BT::OutputPort<std::vector<int>>("place_counts")
    };
  }

  BT::NodeStatus onStart() override { return BT::NodeStatus::RUNNING; }
  BT::NodeStatus onRunning() override;
  void onHalted() override {}

  void ftCallback(const geometry_msgs::msg::WrenchStamped::SharedPtr msg);
  void loadObjectLabelsFromParams();

private:
  std::shared_ptr<rclcpp::Node> node_;
  rclcpp::Logger logger_;
  std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
  rclcpp::Publisher<moveit_msgs::msg::PlanningScene>::SharedPtr planning_scene_pub_;
  rclcpp::Client<std_srvs::srv::SetBool>::SharedPtr gripper_client_;
  std::shared_ptr<tf2_ros::Buffer> tf_buffer_;

  std::mutex ft_mutex_;
  std::optional<double> latest_fz_;
  std::optional<double> prev_fz_;
  const double change_thresh_n_ = 3.0;
  static constexpr int kAttachRequiredStreak = 3;
  int attach_detect_streak_ = 0;

  std::atomic<bool> exec_in_progress_{false};
  std::atomic<bool> stop_requested_{false};
  bool gripper_available_ = false;

  std::vector<std::string> ordered_labels_;
  bool labels_loaded_ = false;

  rclcpp::Publisher<move_program_interfaces::msg::PlacementEvent>::SharedPtr placement_event_pub_;
  
  int getBinIdForObject(const std::string& object_type);
  void publishPlacementEvent(const std::string& object_type, int drawer_id, 
                            bool success, const std::string& failure_reason);
};

}  // namespace manipulation_bt

#endif  // MANIPULATION_BT__DESCEND_TO_BIN_NODE_HPP_
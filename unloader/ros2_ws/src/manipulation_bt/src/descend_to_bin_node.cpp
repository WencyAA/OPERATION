#include "manipulation_bt/descend_to_bin_node.hpp"
#include <algorithm>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <moveit_msgs/msg/collision_object.hpp>
#include <shape_msgs/msg/solid_primitive.hpp>
#include <move_program_interfaces/msg/placement_event.hpp>
#include <tf2_ros/create_timer_ros.h>

using moveit::planning_interface::MoveGroupInterface;

namespace manipulation_bt
{

DescendToBin::DescendToBin(
    const std::string& name,
    const BT::NodeConfiguration& config,
    std::shared_ptr<rclcpp::Node> node,
    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group)
    : BT::StatefulActionNode(name, config)
    , node_(std::move(node))
    , logger_(node_->get_logger())
    , move_group_(std::move(move_group))
{
    loadObjectLabelsFromParams();
    
    planning_scene_pub_ = node_->create_publisher<moveit_msgs::msg::PlanningScene>(
        "/planning_scene", 10);
    
    placement_event_pub_ = node_->create_publisher<move_program_interfaces::msg::PlacementEvent>(
        "/placement_event", 10);
    
    tf_buffer_ = std::make_shared<tf2_ros::Buffer>(node_->get_clock());
    auto timer_interface = std::make_shared<tf2_ros::CreateTimerROS>(
        node_->get_node_base_interface(),
        node_->get_node_timers_interface());
    tf_buffer_->setCreateTimerInterface(timer_interface);
    
    RCLCPP_INFO(logger_, "[DescendToBin] Node initialized");
}

int DescendToBin::getBinIdForObject(const std::string& object_type) {
    static const std::map<std::string, int> object_to_drawer_id = {
        {"small_plate", 7},
        {"medium_plate", 6},
        {"large_rectangle", 5},
        {"bowl", 2},
        {"large_round", 8}
    };

    auto it = object_to_drawer_id.find(object_type);
    if (it != object_to_drawer_id.end()) {
        return it->second;
    }

    RCLCPP_WARN(logger_, "[DescendToBin] Unknown object type: %s, defaulting to drawer 1", object_type.c_str());
    return 1;
}

void DescendToBin::publishPlacementEvent(const std::string& object_type, int drawer_id, bool success, const std::string& failure_reason) {
    auto event_msg = move_program_interfaces::msg::PlacementEvent();
    event_msg.header.stamp = node_->now();
    event_msg.header.frame_id = "base_link";
    event_msg.object_type = object_type;
    event_msg.drawer_id = drawer_id;
    event_msg.success = success;
    event_msg.failure_reason = failure_reason;
    
    placement_event_pub_->publish(event_msg);
    
    if (success) {
        RCLCPP_INFO(logger_, "✅ Published placement success: %s → drawer %d", 
                    object_type.c_str(), drawer_id);
    } else {
        RCLCPP_WARN(logger_, "❌ Published placement failure: %s → drawer %d (reason: %s)", 
                    object_type.c_str(), drawer_id, failure_reason.c_str());
    }
}

void DescendToBin::loadObjectLabelsFromParams() {
  if (labels_loaded_) return;
  auto result = node_->list_parameters({"objects"}, 10);
  std::set<std::string> labels;
  for (const auto& name : result.names) {
    if (name.rfind("objects.", 0) == 0) {
      auto rest = name.substr(std::string("objects.").size());
      auto dot_pos = rest.find('.');
      if (dot_pos == std::string::npos) continue;
      std::string label = rest.substr(0, dot_pos);
      labels.insert(label);
    }
  }
  ordered_labels_.assign(labels.begin(), labels.end());
  labels_loaded_ = true;
}

void DescendToBin::ftCallback(const geometry_msgs::msg::WrenchStamped::SharedPtr msg) {
  std::lock_guard<std::mutex> lk(ft_mutex_);
  latest_fz_ = msg->wrench.force.z;
}

BT::NodeStatus DescendToBin::onRunning() {
  attach_detect_streak_ = 0;
  stop_requested_.store(false, std::memory_order_relaxed);
  
  if (!gripper_client_) {
    gripper_client_ = node_->create_client<std_srvs::srv::SetBool>("gripper_control");
  }
  gripper_available_ = gripper_client_->wait_for_service(std::chrono::milliseconds(50));

  try {
    const std::string planning_frame = move_group_->getPlanningFrame();
    std::vector<geometry_msgs::msg::Pose> bins;
    std::array<double,3> bin_size{0.37, 0.27, 0.18};
    (void)getInput("bins", bins);
    (void)getInput("bin_size", bin_size);

    const double wall_thickness = 0.01;
    const double z_height = 0.13;
    const double bin_x = bin_size[0];
    const double bin_y = bin_size[1];
    const double z_center = z_height * 0.5;

    std::vector<moveit_msgs::msg::CollisionObject> bin_objects;
    bin_objects.reserve(bins.size());

    for (size_t i = 0; i < bins.size(); ++i) {
      const auto& c = bins[i].position;
      moveit_msgs::msg::CollisionObject bin_obj;
      bin_obj.header.frame_id = planning_frame;
      bin_obj.id = std::string("bin_") + std::to_string(i) + std::string("_shrunk");

      shape_msgs::msg::SolidPrimitive front; front.type = front.BOX;
      front.dimensions = {wall_thickness, bin_y, z_height};
      geometry_msgs::msg::Pose p_front; p_front.orientation.w = 1.0;
      p_front.position.x = c.x + bin_x * 0.5;
      p_front.position.y = c.y;
      p_front.position.z = z_center;

      shape_msgs::msg::SolidPrimitive back; back.type = back.BOX;
      back.dimensions = {wall_thickness, bin_y, z_height};
      geometry_msgs::msg::Pose p_back; p_back.orientation.w = 1.0;
      p_back.position.x = c.x - bin_x * 0.5;
      p_back.position.y = c.y;
      p_back.position.z = z_center;

      shape_msgs::msg::SolidPrimitive side_l; side_l.type = side_l.BOX;
      side_l.dimensions = {bin_x, wall_thickness, z_height};
      geometry_msgs::msg::Pose p_side_l; p_side_l.orientation.w = 1.0;
      p_side_l.position.x = c.x;
      p_side_l.position.y = c.y + bin_y * 0.5;
      p_side_l.position.z = z_center;

      shape_msgs::msg::SolidPrimitive side_r; side_r.type = side_r.BOX;
      side_r.dimensions = {bin_x, wall_thickness, z_height};
      geometry_msgs::msg::Pose p_side_r; p_side_r.orientation.w = 1.0;
      p_side_r.position.x = c.x;
      p_side_r.position.y = c.y - bin_y * 0.5;
      p_side_r.position.z = z_center;

      bin_obj.primitives = {front, side_l, side_r, back};
      bin_obj.primitive_poses = {p_front, p_side_l, p_side_r, p_back};
      bin_obj.operation = bin_obj.ADD;
      bin_objects.push_back(bin_obj);
    }

    moveit_msgs::msg::PlanningScene ps;
    ps.is_diff = true;
    ps.world.collision_objects = bin_objects;
    planning_scene_pub_->publish(ps);
    RCLCPP_INFO(logger_, "[DescendToBin] Published %zu shrunk bin outlines (height=%.2f m)", bin_objects.size(), z_height);
  } catch (const std::exception& e) {
    RCLCPP_WARN(logger_, "[DescendToBin] Failed to publish shrunk bin walls: %s", e.what());
  }

  std::string object_class;
  (void)getInput("object_class", object_class);
  RCLCPP_INFO(logger_, "[DescendToBin] Object class: %s", object_class.c_str());
  
  int drawer_id = getBinIdForObject(object_class);
  
  std::vector<int> place_counts;
  (void)getInput("place_counts", place_counts);
  if (place_counts.size() < ordered_labels_.size()) {
    place_counts.resize(ordered_labels_.size(), 0);
  }
  int place_count = 0;
  size_t idx = 0;
  auto it_label = std::find(ordered_labels_.begin(), ordered_labels_.end(), object_class);
  if (it_label != ordered_labels_.end()) {
    idx = static_cast<size_t>(std::distance(ordered_labels_.begin(), it_label));
    place_count = static_cast<int>(idx < place_counts.size() ? place_counts[idx] : 0);
  } else {
    RCLCPP_WARN(logger_, "[DescendToBin] Unknown object_class '%s' for place_counts indexing", object_class.c_str());
  }

  std::vector<geometry_msgs::msg::Pose> waypoints;
  geometry_msgs::msg::Pose start_pose = move_group_->getCurrentPose().pose;
  geometry_msgs::msg::Pose target_pose = start_pose;
  target_pose.position.z -= 0.33 - static_cast<double>(place_count) * 0.01;
  waypoints.push_back(target_pose);

  moveit_msgs::msg::RobotTrajectory trajectory_msg;
  const double eef_step = 0.01;
  const double jump_threshold = 0.0;
  double fraction = move_group_->computeCartesianPath(waypoints, eef_step, jump_threshold, trajectory_msg);
  if (fraction <= 0.99) {
    RCLCPP_WARN(logger_, "[DescendToBin] Cartesian path incomplete (%.2f%%)", fraction * 100.0);
    publishPlacementEvent(object_class, drawer_id, false, "cartesian_path_incomplete");
  }

  robot_trajectory::RobotTrajectory robot_traj(move_group_->getRobotModel(), move_group_->getName());
  robot_traj.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);
  trajectory_processing::IterativeParabolicTimeParameterization iptp;
  const double velocity_scaling = 0.8;
  const double acceleration_scaling = 0.8;
  if (!iptp.computeTimeStamps(robot_traj, velocity_scaling, acceleration_scaling)) {
    RCLCPP_ERROR(logger_, "[DescendToBin] Time parameterization failed.");
    publishPlacementEvent(object_class, drawer_id, false, "time_parameterization_failed");
    return BT::NodeStatus::FAILURE;
  }

  robot_traj.getRobotTrajectoryMsg(trajectory_msg);
  MoveGroupInterface::Plan plan;
  plan.trajectory_ = trajectory_msg;

  {
    std::lock_guard<std::mutex> lk(ft_mutex_);
    prev_fz_ = latest_fz_;
  }

  exec_in_progress_.store(true, std::memory_order_relaxed);
  if (plan.trajectory_.joint_trajectory.points.empty() || plan.trajectory_.joint_trajectory.joint_names.empty()) {
    RCLCPP_ERROR(logger_, "[DescendToBin] Plan has empty trajectory; skipping execute to avoid crash");
    exec_in_progress_.store(false, std::memory_order_relaxed);
    publishPlacementEvent(object_class, drawer_id, false, "empty_trajectory");
    return BT::NodeStatus::FAILURE;
  }
  
  auto exec_future = std::async(std::launch::async, [this, &plan]() {
    try {
      return move_group_->execute(plan);
    } catch (const std::exception &e) {
      RCLCPP_ERROR(logger_, "[DescendToBin] Exception during execute: %s", e.what());
      return moveit::core::MoveItErrorCode(moveit::core::MoveItErrorCode::FAILURE);
    }
  });

  const double timeout_s = 5.0;
  rclcpp::Time start = node_->get_clock()->now();
  while (exec_future.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready) {
    std::optional<double> latest;
    {
      std::lock_guard<std::mutex> lk(ft_mutex_);
      latest = latest_fz_;
    }
    if (prev_fz_.has_value() && latest.has_value()) {
      double delta = *latest - *prev_fz_;
      if (delta < -change_thresh_n_) {
        attach_detect_streak_ = std::min(attach_detect_streak_ + 1, kAttachRequiredStreak);
      } else {
        attach_detect_streak_ = 0;
      }
      if (attach_detect_streak_ >= kAttachRequiredStreak) {
        RCLCPP_WARN(logger_, "[DescendToBin] FT drop detected %d times consecutively. Requesting stop.", attach_detect_streak_);
        stop_requested_.store(true, std::memory_order_relaxed);
        break;
      }
    }
    if ((node_->get_clock()->now() - start).seconds() > timeout_s) {
      RCLCPP_WARN(logger_, "[DescendToBin] Timeout waiting for execute to complete");
      publishPlacementEvent(object_class, drawer_id, false, "execution_timeout");
      break;
    }
  }

  moveit::core::MoveItErrorCode exec_result = moveit::core::MoveItErrorCode::FAILURE;
  if (exec_future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
    exec_result = exec_future.get();
  }
  exec_in_progress_.store(false, std::memory_order_relaxed);

  if (stop_requested_.load(std::memory_order_relaxed)) {
    RCLCPP_ERROR(logger_, "[DescendToBin] Stopped due to FT change.");
    stop_requested_.store(false, std::memory_order_relaxed);

    const double z_threshold_m = 0.15;
    const std::string base_frame = "link_base";
    const std::string tcp_frame  = "link_tcp";
    bool can_tf = tf_buffer_ && tf_buffer_->canTransform(base_frame, tcp_frame, tf2::TimePointZero, tf2::durationFromSec(0.25));
    if (!can_tf) {
      RCLCPP_ERROR(logger_, "[DescendToBin] TF unavailable for %s -> %s; not dropping.", base_frame.c_str(), tcp_frame.c_str());
      publishPlacementEvent(object_class, drawer_id, false, "tf_unavailable");
      return BT::NodeStatus::FAILURE;
    }
    geometry_msgs::msg::TransformStamped tf_stamped;
    try {
      tf_stamped = tf_buffer_->lookupTransform(base_frame, tcp_frame, tf2::TimePointZero, tf2::durationFromSec(0.25));
    } catch (const tf2::TransformException& ex) {
      RCLCPP_ERROR(logger_, "[DescendToBin] TF lookup failed: %s", ex.what());
      publishPlacementEvent(object_class, drawer_id, false, "tf_lookup_failed");
      return BT::NodeStatus::FAILURE;
    }
    double tcp_z = tf_stamped.transform.translation.z;
    if (tcp_z >= z_threshold_m) {
      RCLCPP_INFO(logger_, "[DescendToBin] TCP z=%.3f m >= %.2f m; not dropping.", tcp_z, z_threshold_m);
      publishPlacementEvent(object_class, drawer_id, false, "tcp_height_too_high");
      return BT::NodeStatus::FAILURE;
    }

    if (gripper_available_) {
      auto req = std::make_shared<std_srvs::srv::SetBool::Request>();
      req->data = false;
      auto fut = gripper_client_->async_send_request(req);
      (void)fut.wait_for(std::chrono::milliseconds(200));
    }
    
    if (it_label != ordered_labels_.end() && idx < place_counts.size()) {
      place_counts[idx] = place_count + 1;
      (void)setOutput("place_counts", place_counts);
      RCLCPP_INFO(logger_, "[DescendToBin] Incremented place_counts[%zu] for '%s' to %d",
                  idx, object_class.c_str(), place_counts[idx]);
      publishPlacementEvent(object_class, drawer_id, true, "");
    } else {
      RCLCPP_WARN(logger_, "[DescendToBin] Skipping increment: unknown object_class '%s'", object_class.c_str());
      publishPlacementEvent(object_class, drawer_id, false, "unknown_object_class");
    }
    return BT::NodeStatus::SUCCESS;
  }

  if (exec_result == moveit::core::MoveItErrorCode::SUCCESS) {
    RCLCPP_INFO(logger_, "[DescendToBin] Descend succeeded.");
    if (gripper_available_) {
      auto req = std::make_shared<std_srvs::srv::SetBool::Request>();
      req->data = false;
      auto fut = gripper_client_->async_send_request(req);
      (void)fut.wait_for(std::chrono::milliseconds(200));
    }
    
    if (it_label != ordered_labels_.end() && idx < place_counts.size()) {
      place_counts[idx] = place_count + 1;
      (void)setOutput("place_counts", place_counts);
      RCLCPP_INFO(logger_, "[DescendToBin] Incremented place_counts[%zu] for '%s' to %d",
                  idx, object_class.c_str(), place_counts[idx]);
      publishPlacementEvent(object_class, drawer_id, true, "");
    } else {
      RCLCPP_WARN(logger_, "[DescendToBin] Skipping increment: unknown object_class '%s'", object_class.c_str());
      publishPlacementEvent(object_class, drawer_id, false, "unknown_object_class");
    }
    return BT::NodeStatus::SUCCESS;
  }
  
  RCLCPP_ERROR(logger_, "[DescendToBin] Execution failed: %d", exec_result.val);
  if (gripper_available_) {
    auto req = std::make_shared<std_srvs::srv::SetBool::Request>();
    req->data = false;
    auto fut = gripper_client_->async_send_request(req);
    (void)fut.wait_for(std::chrono::milliseconds(200));
  }
  
  publishPlacementEvent(object_class, drawer_id, false, "execution_failed");
  return BT::NodeStatus::FAILURE;
}

}  // namespace manipulation_bt

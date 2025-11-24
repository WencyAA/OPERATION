#include "manipulation_bt/move_to_above_bin_pose_node.hpp"
#include <geometry_msgs/msg/pose.hpp>
#include <algorithm>
#include <sstream>
#include <Eigen/Geometry>
#include <cmath>
void MoveToAboveBinPose::loadObjectPositionsFromParams() {
  if (object_positions_loaded_) return;
  // Accept either:
  //  - objects.<label>.x / objects.<label>.y (numeric)
  //  - objects.<label> (string bin label), resolved via bins.<bin>.x / bins.<bin>.y
  auto result = node_->list_parameters({"objects"}, 10);
  std::cout << "Object-related parameters discovered: " << result.names.size() << std::endl;
  for (const auto& name : result.names) {
    if (name.rfind("objects.", 0) != 0) continue;
    const auto rest = name.substr(std::string("objects.").size());
    const auto dot_pos = rest.find('.');

    if (dot_pos == std::string::npos) {
      // Form: objects.<label> holding a string bin label
      const std::string label = rest;
      try {
        const std::string bin_label = node_->get_parameter(name).as_string();
        const std::string px = std::string("bins.") + bin_label + ".x";
        const std::string py = std::string("bins.") + bin_label + ".y";
        if (node_->has_parameter(px) && node_->has_parameter(py)) {
          try {
            const double x = node_->get_parameter(px).as_double();
            const double y = node_->get_parameter(py).as_double();
            object_positions_[label] = BinPosition{x, y};
          } catch (...) {
            RCLCPP_WARN(logger_, "[MoveToAboveBinPose] Bin params for '%s' not numeric (%s/%s)", bin_label.c_str(), px.c_str(), py.c_str());
          }
        } else {
          RCLCPP_WARN(logger_, "[MoveToAboveBinPose] Missing bin params for '%s' (%s/%s)", bin_label.c_str(), px.c_str(), py.c_str());
        }
      } catch (...) {
        // Not a string; ignore here, numeric branch will handle if present
      }
      continue;
    }

    // Numeric branch: objects.<label>.x / objects.<label>.y
    const std::string label = rest.substr(0, dot_pos);
    const std::string suffix = rest.substr(dot_pos + 1);
    if (suffix == "x" || suffix == "y") {
      try {
        const double v = node_->get_parameter(name).as_double();
        auto& pos = object_positions_[label];
        if (suffix == "x") pos.x = v; else pos.y = v;
      } catch (...) {
        RCLCPP_WARN(logger_, "[MoveToAboveBinPose] Parameter '%s' not a double", name.c_str());
      }
    }
  }

  std::cout << "Object positions loaded: " << object_positions_.size() << std::endl;
  for (const auto& kv : object_positions_) {
    std::cout << "Object position: " << kv.first << " " << kv.second.x << " " << kv.second.y << std::endl;
  }

  // If none loaded, define defaults for existing known labels
  if (object_positions_.empty()) {
    object_positions_["small_plate"] = BinPosition{-0.05, 0.3};
    object_positions_["medium_plate"] = BinPosition{-0.05, 0.3};
    object_positions_["bowl"] = BinPosition{-0.05, 0.3};
    object_positions_["large_round"] = BinPosition{-0.05, 0.3};
    object_positions_["large_rectangle"] = BinPosition{-0.05, 0.3};
    RCLCPP_WARN(logger_, "[MoveToAboveBinPose] No object positions provided; using default positions");
  }

  // Build ordered labels vector for place_counts indexing, in lexicographic order for stability
  ordered_labels_.clear();
  for (const auto& kv : object_positions_) ordered_labels_.push_back(kv.first);
  std::sort(ordered_labels_.begin(), ordered_labels_.end());
  object_positions_loaded_ = true;
}

void MoveToAboveBinPose::ensureMappingInitialized() {
  if (map_initialized_) return;
  // Default mapping; adjust as needed
  class_to_bin_map_ = {
    {"small_plate", 0},
    {"medium_plate", 0},
    {"bowl", 0},
    {"large_round", 0},
    {"large_rectangle", 0}
  };
  map_initialized_ = true;
}

BT::NodeStatus MoveToAboveBinPose::tick() {
  ensureMappingInitialized();
  std::string object_class;
  (void)getInput("object_class", object_class);
  // TODO: fail if object_class is not found
  if (object_class.empty()) object_class = "small plate";
  int place_count = 0;
  std::vector<int> place_counts;
  if (getInput("place_counts", place_counts)) {
    auto it = std::find(ordered_labels_.begin(), ordered_labels_.end(), object_class);
    if (it != ordered_labels_.end()) {
      size_t idx = static_cast<size_t>(std::distance(ordered_labels_.begin(), it));
      if (idx < place_counts.size()) {
        place_count = place_counts[idx];
      } else {
        // Missing entry defaults to 0 for this object
        place_count = 0;
      }
    } else {
      // Unknown label defaults to 0
      place_count = 0;
    }
  } else {
    // No vector provided; default to 0 for all objects
    place_count = 0;
  }

  // Resolve coordinates for the object label
  double bin_x = object_positions_.count(object_class) ? object_positions_[object_class].x : -0.1;
  double bin_y = object_positions_.count(object_class) ? object_positions_[object_class].y : 0.3;

  bool deep_dish = object_class == "bowl" || object_class == "large_round" || object_class == "large_rectangle";

  // Output bin_id for downstream nodes
  int bin_id = 0;
  auto map_it = class_to_bin_map_.find(object_class);
  if (map_it != class_to_bin_map_.end()) {
    bin_id = map_it->second;
  }
  (void)setOutput("bin_id", bin_id);

  // Compute a simple grid offset inside the bin based on per-object place_count
  // This spreads placements in columns within the bin footprint.
  // const int cols = 3;
  // const double spacing = 0.03; // meters between placed items
  // int col = place_count % cols;
  // int row = place_count / cols;
  // double offset_x = (static_cast<double>(col) - (cols - 1) * 0.5) * spacing;
  // double offset_y = -static_cast<double>(row) * spacing;

  geometry_msgs::msg::Pose target_pose;
  target_pose.position.x = bin_x; // std::max(bin_x - 0.02 * static_cast<double>(place_count), -0.2);
  target_pose.position.y = bin_y;
  target_pose.position.z = 0.28 + (deep_dish ? 0.03 : 0.0);

  // Orientation selection: for certain classes, use default (1,0,0,0)
  bool use_default_orientation = (object_class == "bowl" || object_class == "large_round");
  if (use_default_orientation) {
    target_pose.orientation.x = 1.0;
    target_pose.orientation.y = 0.0;
    target_pose.orientation.z = 0.0;
    target_pose.orientation.w = 0.0;
  } else {
    // Compute orientation so that tcp +Z faces world -Z, then minimal yaw mapping ±x_obj -> +y_base.
    // We are given attached_pose as TCP pose in object frame (T_obj_tcp).
    Eigen::Matrix3d R_obj_tcp = Eigen::Matrix3d::Identity();
    if (auto attached_res = getInput<geometry_msgs::msg::Pose>("attached_pose")) {
      const auto &attached_pose_obj_tcp = attached_res.value();
      Eigen::Quaterniond q_obj_tcp(attached_pose_obj_tcp.orientation.w,
                                   attached_pose_obj_tcp.orientation.x,
                                   attached_pose_obj_tcp.orientation.y,
                                   attached_pose_obj_tcp.orientation.z);
      R_obj_tcp = q_obj_tcp.normalized().toRotationMatrix();
    }

    // Step 1: Align TCP +Z to world -Z exactly by rotating the object frame.
    Eigen::Vector3d z_tcp_in_obj = R_obj_tcp.col(2);              // TCP +Z in object frame
    Eigen::Vector3d target_negZ(0.0, 0.0, -1.0);
    Eigen::Matrix3d R_align = Eigen::Matrix3d::Identity();
    const double dot = z_tcp_in_obj.dot(target_negZ);
    const double eps = 1e-6;
    if (dot > 1.0 - eps) {
      // Already aligned
      R_align.setIdentity();
    } else if (dot < -1.0 + eps) {
      // 180 deg away: rotate about any world axis orthogonal to Z, choose X
      R_align = Eigen::AngleAxisd(M_PI, Eigen::Vector3d::UnitX()).toRotationMatrix();
    } else {
      Eigen::Vector3d axis = z_tcp_in_obj.cross(target_negZ);
      double angle = std::acos(std::max(-1.0, std::min(1.0, dot)));
      axis.normalize();
      R_align = Eigen::AngleAxisd(angle, axis).toRotationMatrix();
    }

  // Step 2: Choose minimal yaw about world Z to map either +x_obj or -x_obj to +y_base.
    auto wrap_to_pi = [](double a) {
      while (a > M_PI) a -= 2.0 * M_PI;
      while (a < -M_PI) a += 2.0 * M_PI;
      return a;
    };
    Eigen::Vector3d x0 = R_align * Eigen::Vector3d::UnitX();
    double theta0 = std::atan2(x0.y(), x0.x());
    double phi_plus  = wrap_to_pi(M_PI / 2.0 - theta0);   // +x -> +y
    double phi_minus = wrap_to_pi(-M_PI / 2.0 - theta0);  // -x -> +y
    double phi = std::abs(phi_plus) <= std::abs(phi_minus) ? phi_plus : phi_minus;
    Eigen::Matrix3d Rz_phi = Eigen::AngleAxisd(phi, Eigen::Vector3d::UnitZ()).toRotationMatrix();

    // Compose R_world_obj and compute TCP orientation in world
    Eigen::Matrix3d R_world_obj = Rz_phi * R_align;
    Eigen::Matrix3d R_world_tcp = R_world_obj * R_obj_tcp;

    Eigen::Quaterniond q_world_tcp(R_world_tcp);
    q_world_tcp.normalize();
    target_pose.orientation.x = q_world_tcp.x();
    target_pose.orientation.y = q_world_tcp.y();
    target_pose.orientation.z = q_world_tcp.z();
    target_pose.orientation.w = q_world_tcp.w();
  }

  // Publish target pose for visualization
  if (!target_pose_pub_) {
    target_pose_pub_ = node_->create_publisher<geometry_msgs::msg::PoseStamped>("/move_to_above_bin/target_pose", 10);
  }
  geometry_msgs::msg::PoseStamped ps;
  ps.header.stamp = node_->get_clock()->now();
  ps.header.frame_id = move_group_->getPlanningFrame();
  ps.pose = target_pose;
  target_pose_pub_->publish(ps);

  move_group_->setPoseTarget(target_pose);
  moveit::planning_interface::MoveGroupInterface::Plan plan;
  if (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS) {
    auto result = move_group_->move();
    if (result == moveit::core::MoveItErrorCode::SUCCESS) {
      RCLCPP_INFO(logger_, "[MoveToAboveBinPose] Move to pre-place pose succeeded.");
      return BT::NodeStatus::SUCCESS;
    } else {
      RCLCPP_ERROR(logger_, "[MoveToAboveBinPose] Execution failed: %d", result.val);
      return BT::NodeStatus::FAILURE;
    }
  }

  RCLCPP_WARN(logger_, "[MoveToAboveBinPose] Planning failed");
  return BT::NodeStatus::FAILURE;
}


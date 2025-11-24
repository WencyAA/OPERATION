#include "manipulation_bt/initialize_moveit_node.hpp"
#include <chrono>
#include <set>
#include <vector>
#include <string>

using namespace std::chrono_literals;

BT::NodeStatus InitializeMoveIt::tick() {
  RCLCPP_INFO(logger_, "[InitializeMoveIt] Configuring MoveGroup settings");
  move_group_->setMaxVelocityScalingFactor(0.8);
  move_group_->setMaxAccelerationScalingFactor(0.5);
  move_group_->setPlanningTime(1.0);
  move_group_->setEndEffectorLink("link_tcp");
  move_group_->setPoseReferenceFrame("link_base"); 
  move_group_->startStateMonitor(); 

  // Clear existing planning scene (attached + world objects) before adding fixed objects
  RCLCPP_INFO(logger_, "[InitializeMoveIt] Clearing PlanningScene: detaching and removing existing objects");
  {
    // Detach any attached collision objects
    const auto attached_objects_map = planning_scene_interface_->getAttachedObjects();
    if (!attached_objects_map.empty()) {
      for (const auto &entry : attached_objects_map) {
        const std::string &object_id = entry.first;
        try {
          move_group_->detachObject(object_id);
        } catch (const std::exception &e) {
          RCLCPP_WARN(logger_, "[InitializeMoveIt] Failed to detach object '%s': %s", object_id.c_str(), e.what());
        }
      }
    }

    // Remove all known world collision objects
    const auto world_object_ids = planning_scene_interface_->getKnownObjectNames();
    if (!world_object_ids.empty()) {
      planning_scene_interface_->removeCollisionObjects(world_object_ids);
    }
  }

  RCLCPP_INFO(logger_, "[InitializeMoveIt] Building collision objects");
  // Dishwasher
  moveit_msgs::msg::CollisionObject dishwasher;
  dishwasher.header.frame_id = move_group_->getPlanningFrame();
  dishwasher.id = "dishwasher";
  shape_msgs::msg::SolidPrimitive prim_box;
  prim_box.type = prim_box.BOX;
  prim_box.dimensions = {1.0, 0.8, 0.83};
  geometry_msgs::msg::Pose pose_box;
  pose_box.position.x = 0.55;
  pose_box.position.y = 0;
  pose_box.position.z = -0.55;
  tf2::Quaternion q;
  q.setRPY(0, 0, 0);
  pose_box.orientation = tf2::toMsg(q);
  dishwasher.primitives.push_back(prim_box);
  dishwasher.primitive_poses.push_back(pose_box);
  dishwasher.operation = dishwasher.ADD;

  // Frame
  moveit_msgs::msg::CollisionObject frame;
  frame.header.frame_id = move_group_->getPlanningFrame();
  frame.id = "frame";
  shape_msgs::msg::SolidPrimitive prim_frame;
  prim_frame.type = prim_frame.BOX;
  prim_frame.dimensions = {0.82, 1.4, 0.95};
  geometry_msgs::msg::Pose pose_frame;
  pose_frame.position.x = -0.34;
  pose_frame.position.y = 0;
  pose_frame.position.z = -0.475;
  pose_frame.orientation = tf2::toMsg(q);
  frame.primitives.push_back(prim_frame);
  frame.primitive_poses.push_back(pose_frame);
  frame.operation = frame.ADD;

  // Belly camera
  moveit_msgs::msg::CollisionObject belly_camera;
  belly_camera.header.frame_id = move_group_->getPlanningFrame();
  belly_camera.id = "belly_camera";
  shape_msgs::msg::SolidPrimitive prim_belly_camera;
  prim_belly_camera.type = prim_belly_camera.BOX;
  prim_belly_camera.dimensions = {0.07, 0.13, 0.25};
  geometry_msgs::msg::Pose pose_belly_camera;
  pose_belly_camera.position.x = 0.1;
  pose_belly_camera.position.y = 0;
  pose_belly_camera.position.z = 0.07;
  pose_frame.orientation = tf2::toMsg(q);
  belly_camera.primitives.push_back(prim_belly_camera);
  belly_camera.primitive_poses.push_back(pose_belly_camera);
  belly_camera.operation = belly_camera.ADD;

  // Ceiling
  moveit_msgs::msg::CollisionObject ceiling;
  ceiling.header.frame_id = move_group_->getPlanningFrame();
  ceiling.id = "ceiling";
  shape_msgs::msg::SolidPrimitive prim_ceiling;
  prim_ceiling.type = prim_ceiling.BOX;
  prim_ceiling.dimensions = {0.82, 1.2, 0.04};
  geometry_msgs::msg::Pose pose_ceiling;
  pose_ceiling.position.x = 0;
  pose_ceiling.position.y = 0;
  pose_ceiling.position.z = 1.0;
  pose_ceiling.orientation = tf2::toMsg(q);
  ceiling.primitives.push_back(prim_ceiling);
  ceiling.primitive_poses.push_back(pose_ceiling);
  ceiling.operation = ceiling.ADD;

  // Bins: read positions from parameters and build walls with fixed size
  struct BinCenter { double x{0.0}; double y{0.0}; };
  std::vector<BinCenter> bin_centers;

  // Collect bin labels under namespace "bins"
  auto bins_ns = node_->list_parameters({"bins"}, 10);
  std::set<std::string> bin_labels;
  for (const auto &name : bins_ns.names) {
    if (name.rfind("bins.", 0) == 0) {
      auto rest = name.substr(std::string("bins.").size());
      auto dot_pos = rest.find('.');
      if (dot_pos == std::string::npos) continue;
      bin_labels.insert(rest.substr(0, dot_pos));
    }
  }

  for (const auto &label : bin_labels) {
    BinCenter c;
    std::string px = std::string("bins.") + label + ".x";
    std::string py = std::string("bins.") + label + ".y";
    if (node_->has_parameter(px) && node_->has_parameter(py)) {
      try {
        c.x = node_->get_parameter(px).as_double();
        c.y = node_->get_parameter(py).as_double();
        bin_centers.push_back(c);
      } catch (...) {
        RCLCPP_WARN(logger_, "[InitializeMoveIt] Failed to read parameters for bin '%s'", label.c_str());
      }
    }
  }

  if (bin_centers.empty()) {
    // Fallback to two default bins if none configured
    bin_centers.push_back(BinCenter{-0.175, 0.275});
    bin_centers.push_back(BinCenter{-0.175, -0.275});
    RCLCPP_WARN(logger_, "[InitializeMoveIt] No bins configured; using default two bins");
  }

  const double bin_size_x = 0.37;
  const double bin_size_y = 0.27;
  const double bin_size_z = 0.18;
  const double wall_thickness = 0.01;
  const double center_z = bin_size_z * 0.5;

  std::vector<moveit_msgs::msg::CollisionObject> bin_objects;
  std::vector<geometry_msgs::msg::Pose> bin_center_poses;
  bin_objects.reserve(bin_centers.size());
  bin_center_poses.reserve(bin_centers.size());

  for (size_t i = 0; i < bin_centers.size(); ++i) {
    const auto &c = bin_centers[i];

    moveit_msgs::msg::CollisionObject bin_obj;
    bin_obj.header.frame_id = move_group_->getPlanningFrame();
    bin_obj.id = std::string("bin_") + std::to_string(i);

    // Front (positive X)
    shape_msgs::msg::SolidPrimitive front; front.type = front.BOX;
    front.dimensions = {wall_thickness, bin_size_y, bin_size_z};
    geometry_msgs::msg::Pose p_front; p_front.orientation = tf2::toMsg(q);
    p_front.position.x = c.x + bin_size_x * 0.5;
    p_front.position.y = c.y;
    p_front.position.z = center_z;

    // Back (negative X)
    shape_msgs::msg::SolidPrimitive back; back.type = back.BOX;
    back.dimensions = {wall_thickness, bin_size_y, bin_size_z};
    geometry_msgs::msg::Pose p_back; p_back.orientation = tf2::toMsg(q);
    p_back.position.x = c.x - bin_size_x * 0.5;
    p_back.position.y = c.y;
    p_back.position.z = center_z;

    // Left side (positive Y)
    shape_msgs::msg::SolidPrimitive side_l; side_l.type = side_l.BOX;
    side_l.dimensions = {bin_size_x, wall_thickness, bin_size_z};
    geometry_msgs::msg::Pose p_side_l; p_side_l.orientation = tf2::toMsg(q);
    p_side_l.position.x = c.x;
    p_side_l.position.y = c.y + bin_size_y * 0.5;
    p_side_l.position.z = center_z;

    // Right side (negative Y)
    shape_msgs::msg::SolidPrimitive side_r; side_r.type = side_r.BOX;
    side_r.dimensions = {bin_size_x, wall_thickness, bin_size_z};
    geometry_msgs::msg::Pose p_side_r; p_side_r.orientation = tf2::toMsg(q);
    p_side_r.position.x = c.x;
    p_side_r.position.y = c.y - bin_size_y * 0.5;
    p_side_r.position.z = center_z;

    bin_obj.primitives.push_back(front);
    bin_obj.primitive_poses.push_back(p_front);
    bin_obj.primitives.push_back(side_l);
    bin_obj.primitive_poses.push_back(p_side_l);
    bin_obj.primitives.push_back(side_r);
    bin_obj.primitive_poses.push_back(p_side_r);
    bin_obj.primitives.push_back(back);
    bin_obj.primitive_poses.push_back(p_back);
    bin_obj.operation = bin_obj.ADD;

    bin_objects.push_back(bin_obj);

    geometry_msgs::msg::Pose center_pose; center_pose.orientation = tf2::toMsg(q);
    center_pose.position.x = c.x;
    center_pose.position.y = c.y;
    center_pose.position.z = 0.0; // bin plane at table height; adjust if needed
    bin_center_poses.push_back(center_pose);
  }

  moveit_msgs::msg::PlanningScene ps;
  ps.is_diff = true;
  ps.world.collision_objects = {dishwasher, frame, belly_camera, ceiling};
  ps.world.collision_objects.insert(ps.world.collision_objects.end(), bin_objects.begin(), bin_objects.end());

  RCLCPP_INFO(logger_, "[InitializeMoveIt] Publishing PlanningScene diff");
  planning_scene_pub_->publish(ps);

  // Also keep interface updated (non-blocking call)
  { 
    std::vector<moveit_msgs::msg::CollisionObject> all_objs = {dishwasher, frame, belly_camera, ceiling};
    all_objs.insert(all_objs.end(), bin_objects.begin(), bin_objects.end());
    planning_scene_interface_->applyCollisionObjects(all_objs);
  }

  // Expose bins on the BT blackboard for downstream nodes
  setOutput("bins", bin_center_poses);
  setOutput("bin_size", std::array<double,3>{bin_size_x, bin_size_y, bin_size_z});

  return BT::NodeStatus::SUCCESS;
}
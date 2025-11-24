#include "manipulation_bt/move_to_pre_pick_pose_node.hpp"
#include <tf2/LinearMath/Transform.h>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>
#include "prompt_server/prompt_util.hpp"
#include <shape_msgs/msg/solid_primitive.hpp>
#include <moveit_msgs/msg/collision_object.hpp>

BT::NodeStatus MoveToPrePickPose::tick() {
  geometry_msgs::msg::PoseArray poses;
  if (!getInput("poses", poses)) {
    RCLCPP_ERROR(logger_, "[MoveToPrePickPose] Missing input port 'poses'");
    return BT::NodeStatus::FAILURE;
  }

  bool prompt_user = false;
  getInput("prompt_user", prompt_user);
  bool publish_traj = false;
  getInput("publish_trajectory", publish_traj);
  bool moving = false;
  getInput("moving", moving);

  if (poses.poses.empty()) {
    RCLCPP_WARN(logger_, "[MoveToPrePickPose] No poses provided");
    return BT::NodeStatus::FAILURE;
  }

  if (publish_traj && !display_pub_) {
    display_pub_ = node_->create_publisher<moveit_msgs::msg::DisplayTrajectory>("/display_planned_path", 10);
  }

  if (!planning_scene_pub_) {
    planning_scene_pub_ = node_->create_publisher<moveit_msgs::msg::PlanningScene>("/planning_scene", 10);
  }

  // Publish a thin collision box extending from the target pose's base-frame x toward x=1.0
   try {
    geometry_msgs::msg::Pose pose = poses.poses[0];
     const std::string box_id = "inflated_box";
    double size_x = 0.95 - pose.position.x;
    if (size_x <= 0.0) {
      size_x = 1e-3;  // avoid zero/negative dimensions
    }

    // Remove previous instance
    moveit_msgs::msg::CollisionObject remove_box;
    remove_box.header.frame_id = move_group_->getPlanningFrame();
    remove_box.id = box_id;
    remove_box.operation = remove_box.REMOVE;
    moveit_msgs::msg::PlanningScene ps_remove;
    ps_remove.is_diff = true;
    ps_remove.world.collision_objects = {remove_box};
    planning_scene_pub_->publish(ps_remove);

    // Add updated box
    shape_msgs::msg::SolidPrimitive prim;
    prim.type = prim.BOX;
    prim.dimensions = {size_x, 0.8, 0.04};

    geometry_msgs::msg::Pose pose_box;
    pose_box.position.x = pose.position.x + size_x / 2.0 + 0.1;
    RCLCPP_INFO(logger_, "[MoveToPrePickPose] pose_box.position.x: %.2f", pose_box.position.x);
    RCLCPP_INFO(logger_, "[MoveToPrePickPose] size_x: %.2f", size_x);
    pose_box.position.y = 0.0;
    pose_box.position.z = -0.13;
    tf2::Quaternion q_box;
    q_box.setRPY(0, 0, 0);
    pose_box.orientation = tf2::toMsg(q_box);

    moveit_msgs::msg::CollisionObject box;
    box.header.frame_id = move_group_->getPlanningFrame();
    box.id = box_id;
    box.primitives.push_back(prim);
    box.primitive_poses.push_back(pose_box);
    box.operation = box.ADD;

    moveit_msgs::msg::PlanningScene ps_add;
    ps_add.is_diff = true;
    ps_add.world.collision_objects = {box};
    planning_scene_pub_->publish(ps_add);
  } catch (const std::exception& e) {
    RCLCPP_WARN(logger_, "[MoveToPrePickPose] Failed to update thin collision box: %s", e.what());
  }

  // Add target object bbox from blackboard (if provided), and remember to remove after success
  const std::string target_bbox_id = "target_bbox";
  bool bbox_added = false;
  geometry_msgs::msg::Pose bbox_pose;
  geometry_msgs::msg::Vector3 bbox_dims;
  if (getInput("bbox_pose", bbox_pose) && getInput("bbox_dimensions", bbox_dims)) {
    try {
      // Remove any previous instance
      moveit_msgs::msg::CollisionObject rem;
      rem.header.frame_id = move_group_->getPlanningFrame();
      rem.id = target_bbox_id;
      rem.operation = rem.REMOVE;
      moveit_msgs::msg::PlanningScene ps_rem;
      ps_rem.is_diff = true;
      ps_rem.world.collision_objects = {rem};
      planning_scene_pub_->publish(ps_rem);

      // Add collision box with provided pose/dimensions (assumed base/planning frame)
      shape_msgs::msg::SolidPrimitive prim;
      prim.type = prim.BOX;
      prim.dimensions = {bbox_dims.x, bbox_dims.y, bbox_dims.z};

      moveit_msgs::msg::CollisionObject co;
      co.header.frame_id = move_group_->getPlanningFrame();
      co.id = target_bbox_id;
      co.primitives.push_back(prim);
      co.primitive_poses.push_back(bbox_pose);
      co.operation = co.ADD;

      moveit_msgs::msg::PlanningScene ps_add;
      ps_add.is_diff = true;
      ps_add.world.collision_objects = {co};
      planning_scene_pub_->publish(ps_add);
      bbox_added = true;
      RCLCPP_INFO(logger_, "[MoveToPrePickPose] Added target bbox collision object (%.3f, %.3f, %.3f)", bbox_dims.x, bbox_dims.y, bbox_dims.z);
    } catch (const std::exception& e) {
      RCLCPP_WARN(logger_, "[MoveToPrePickPose] Failed to add target bbox: %s", e.what());
    }
  }

  RCLCPP_INFO(logger_, "[MoveToPrePickPose] Attempting pre-pick on %zu poses (moving=%s)", poses.poses.size(), moving ? "true" : "false");

  for (size_t i = 0; i < poses.poses.size(); ++i) {
    geometry_msgs::msg::Pose pose = poses.poses[i];

    tf2::Transform tf_pose;
    tf2::fromMsg(pose, tf_pose);
    tf2::Vector3 offset;
    if (!moving) {
      offset = tf2::Vector3(0, 0, -0.01);
    } else {
      offset = tf2::Vector3(0, 0, -0.05);
    }
    tf_pose.setOrigin(tf_pose * offset);

    geometry_msgs::msg::Pose pose_approach;
    pose_approach.position.x = tf_pose.getOrigin().x();
    pose_approach.position.y = tf_pose.getOrigin().y();
    pose_approach.position.z = tf_pose.getOrigin().z();
    pose_approach.orientation = tf2::toMsg(tf_pose.getRotation());

    if (moving) {
      pose_approach.position.x -= 0.1;  // apply additional x-offset only when moving
      RCLCPP_INFO(logger_, "[MoveToPrePickPose] Moving, applying additional x-offset");
    }

    RCLCPP_INFO(logger_, "[MoveToPrePickPose] Trying approach: %.2f, %.2f, %.2f",
                pose_approach.position.x, pose_approach.position.y, pose_approach.position.z);

    move_group_->setPoseTarget(pose_approach);
    moveit::planning_interface::MoveGroupInterface::Plan plan;
    if (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS) {
      RCLCPP_INFO(logger_, "[MoveToPrePickPose] Plan found.");

      try {
        // Publish trajectory if requested
        if (publish_traj && display_pub_) {
          RCLCPP_DEBUG(logger_, "[MoveToPrePickPose] Publishing DisplayTrajectory");
          moveit_msgs::msg::DisplayTrajectory display_trajectory;
          display_trajectory.trajectory_start = plan.start_state_;
          display_trajectory.trajectory.push_back(plan.trajectory_);
          display_pub_->publish(display_trajectory);
        }

        RCLCPP_DEBUG(logger_, "[MoveToPrePickPose] Setting pose_index=%zu on blackboard", i);
        setOutput("pose_index", static_cast<int>(i));

        if (prompt_user) {
          RCLCPP_DEBUG(logger_, "[MoveToPrePickPose] Prompting user before execution");
          bool proceed = prompt_server::promptUser(node_, "Found plan. Ready to execute pick?", 15, /*default_response=*/false);
          if (!proceed) {
            RCLCPP_INFO(logger_, "[MoveToPrePickPose] Execution skipped by user or timeout");
            return BT::NodeStatus::FAILURE;
          }
        }

        RCLCPP_INFO(logger_, "[MoveToPrePickPose] Executing plan...");
        if (plan.trajectory_.joint_trajectory.points.empty() || plan.trajectory_.joint_trajectory.joint_names.empty()) {
          RCLCPP_ERROR(logger_, "[MoveToPrePickPose] Plan has empty trajectory; skipping execute to avoid crash");
          return BT::NodeStatus::FAILURE;
        }
        try {
          auto result = move_group_->execute(plan);
          if (result == moveit::core::MoveItErrorCode::SUCCESS) {
            // Remove the target bbox after successful move
            if (bbox_added) {
              try {
                moveit_msgs::msg::CollisionObject rem2;
                rem2.header.frame_id = move_group_->getPlanningFrame();
                rem2.id = target_bbox_id;
                rem2.operation = rem2.REMOVE;
                moveit_msgs::msg::PlanningScene ps_rem2;
                ps_rem2.is_diff = true;
                ps_rem2.world.collision_objects = {rem2};
                planning_scene_pub_->publish(ps_rem2);
              } catch (const std::exception& e) {
                RCLCPP_WARN(logger_, "[MoveToPrePickPose] Failed to remove target bbox: %s", e.what());
              }
            }
            RCLCPP_INFO(logger_, "[MoveToPrePickPose] Approach succeeded.");
            return BT::NodeStatus::SUCCESS;
          } else {
            RCLCPP_ERROR(logger_, "[MoveToPrePickPose] Execution failed: %d", result.val);
            return BT::NodeStatus::FAILURE;
          }
        } catch (const std::exception &e) {
          RCLCPP_ERROR(logger_, "[MoveToPrePickPose] Exception during execute: %s", e.what());
          return BT::NodeStatus::FAILURE;
        }
      } catch (const std::exception& e) {
        RCLCPP_ERROR(logger_, "[MoveToPrePickPose] Exception during post-plan handling: %s", e.what());
        return BT::NodeStatus::FAILURE;
      }
    }
  }

  RCLCPP_WARN(logger_, "[MoveToPrePickPose] No reachable pre-pick pose");
  return BT::NodeStatus::FAILURE;
}
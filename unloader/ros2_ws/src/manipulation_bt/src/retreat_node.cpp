#include "manipulation_bt/retreat_node.hpp"
#include <tf2_eigen/tf2_eigen.hpp>
// listener and buffer provided by header members
#include <cmath>
#include <vector>
#include <moveit/robot_model/joint_model_group.h>
#include <moveit/robot_state/robot_state.h>
#include <moveit_msgs/msg/planning_scene.hpp>
#include <moveit_msgs/msg/collision_object.hpp>
#include <geometric_shapes/shapes.h>
#include <shape_msgs/msg/solid_primitive.hpp>
using namespace std::chrono_literals;

BT::NodeStatus Retreat::tick() {
    RCLCPP_INFO(logger_, "[Retreat] Starting retreat");
    // Remove the inflated box obstacle
    try {
        moveit_msgs::msg::CollisionObject remove_box;
        remove_box.header.frame_id = move_group_->getPlanningFrame();
        remove_box.id = "inflated_box";
        remove_box.operation = remove_box.REMOVE;
        moveit_msgs::msg::PlanningScene ps_remove;
        ps_remove.is_diff = true;
        ps_remove.world.collision_objects = {remove_box};
        planning_scene_pub_->publish(ps_remove);
    } catch (const std::exception& e) {
        RCLCPP_WARN(logger_, "[Retreat] Failed to remove inflated_box: %s", e.what());
    }
    // Use tall bin wall dimensions for all configured bins
    try {
        const std::string planning_frame = move_group_->getPlanningFrame();

        std::vector<geometry_msgs::msg::Pose> bins;
        std::array<double,3> bin_size{0.37, 0.27, 0.18};
        (void)getInput("bins", bins);
        (void)getInput("bin_size", bin_size);

        const double wall_thickness = 0.01;
        const double z_height = bin_size[2]; // restore to full height
        const double z_center = z_height * 0.5; // keep base at z=0
        const double bin_x = bin_size[0];
        const double bin_y = bin_size[1];

        std::vector<moveit_msgs::msg::CollisionObject> bin_objects;
        bin_objects.reserve(bins.size());

        for (size_t i = 0; i < bins.size(); ++i) {
            const auto& c = bins[i].position;
            moveit_msgs::msg::CollisionObject bin_obj;
            bin_obj.header.frame_id = planning_frame;
            bin_obj.id = std::string("bin_") + std::to_string(i) + std::string("_tall");

            // Front (positive X)
            shape_msgs::msg::SolidPrimitive front; front.type = front.BOX;
            front.dimensions = {wall_thickness, bin_y, z_height};
            geometry_msgs::msg::Pose p_front; p_front.orientation.w = 1.0;
            p_front.position.x = c.x + bin_x * 0.5;
            p_front.position.y = c.y;
            p_front.position.z = z_center;

            // Back (negative X)
            shape_msgs::msg::SolidPrimitive back; back.type = back.BOX;
            back.dimensions = {wall_thickness, bin_y, z_height};
            geometry_msgs::msg::Pose p_back; p_back.orientation.w = 1.0;
            p_back.position.x = c.x - bin_x * 0.5;
            p_back.position.y = c.y;
            p_back.position.z = z_center;

            // Left side (positive Y)
            shape_msgs::msg::SolidPrimitive side_l; side_l.type = side_l.BOX;
            side_l.dimensions = {bin_x, wall_thickness, z_height};
            geometry_msgs::msg::Pose p_side_l; p_side_l.orientation.w = 1.0;
            p_side_l.position.x = c.x;
            p_side_l.position.y = c.y + bin_y * 0.5;
            p_side_l.position.z = z_center;

            // Right side (negative Y)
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
        RCLCPP_INFO(logger_, "[Retreat] Restored %zu bin wall outlines to full height (%.2f m)", bin_objects.size(), z_height);
    } catch (const std::exception& e) {
        RCLCPP_WARN(logger_, "[Retreat] Failed to restore bin walls: %s", e.what());
    }

    move_group_->stop();
    // Build one waypoint relative to current pose
    std::vector<geometry_msgs::msg::Pose> waypoints;
    // Ensure start state is up-to-date for planning
    move_group_->setStartStateToCurrentState();

    // Start pose from TF (base->tcp). Wait until transform is available
    const std::string base_frame = "link_base";
    const std::string tcp_frame  = "link_tcp";
    const double max_wait_s = 5.0;
    auto wait_start = node_->now();
    while (rclcpp::ok() &&
           !tf_buffer_->canTransform(base_frame, tcp_frame, tf2::TimePointZero, tf2::durationFromSec(0.25)))
    {
        if ((node_->now() - wait_start).seconds() > max_wait_s) {
            RCLCPP_ERROR(logger_, "[Retreat] Timed out waiting for TF %s -> %s", base_frame.c_str(), tcp_frame.c_str());
            return BT::NodeStatus::FAILURE;
        }
        RCLCPP_WARN_THROTTLE(logger_, *node_->get_clock(), 2000, "[Retreat] Waiting for TF %s -> %s", base_frame.c_str(), tcp_frame.c_str());
        std::this_thread::sleep_for(50ms);
    }

    geometry_msgs::msg::TransformStamped tf_stamped;
    try {
        tf_stamped = tf_buffer_->lookupTransform(base_frame, tcp_frame, tf2::TimePointZero);
    } catch (const tf2::TransformException& ex) {
        RCLCPP_ERROR(logger_, "[Retreat] TF lookup failed after wait: %s", ex.what());
        return BT::NodeStatus::FAILURE;
    }
    geometry_msgs::msg::Pose start_pose_tcp;
    start_pose_tcp.position.x = tf_stamped.transform.translation.x;
    start_pose_tcp.position.y = tf_stamped.transform.translation.y;
    start_pose_tcp.position.z = tf_stamped.transform.translation.z;
    start_pose_tcp.orientation = tf_stamped.transform.rotation;
    geometry_msgs::msg::Pose retreat_pose_tcp = start_pose_tcp;
    retreat_pose_tcp.position.x += 0.02;
    retreat_pose_tcp.position.z += 0.08;

    waypoints.push_back(retreat_pose_tcp);

    moveit_msgs::msg::RobotTrajectory trajectory_msg;
    const double eef_step = 0.01;      // meters
    const double jump_threshold = 0.0; // disabled

    RCLCPP_INFO(logger_, "[Retreat] Computing Cartesian path");
    double fraction = move_group_->computeCartesianPath(waypoints, eef_step, jump_threshold, trajectory_msg);
    if (fraction <= 0.3) {
        RCLCPP_WARN(logger_, "[Retreat] Cartesian path incomplete (%.2f%%). Continuing per policy.", fraction * 100.0);
    }

    // Time parameterize the trajectory
    robot_trajectory::RobotTrajectory robot_traj(move_group_->getRobotModel(), move_group_->getName());
    robot_traj.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);

    trajectory_processing::IterativeParabolicTimeParameterization iptp;
    const double velocity_scaling = 1.0;
    const double acceleration_scaling = 1.0;
    bool time_param_ok = iptp.computeTimeStamps(robot_traj, velocity_scaling, acceleration_scaling);
    if (!time_param_ok) {
        RCLCPP_ERROR(logger_, "[Retreat] Time parameterization failed. Continuing per policy.");
    }
    else {
        RCLCPP_INFO(logger_, "[Retreat] Executing Cartesian plan");
        // Execute Cartesian plan only (no pose-target fallback)
        robot_traj.getRobotTrajectoryMsg(trajectory_msg);
        if (trajectory_msg.joint_trajectory.points.empty() || trajectory_msg.joint_trajectory.joint_names.empty()) {
            RCLCPP_WARN(logger_, "[Retreat] Computed trajectory is empty; skipping execute to avoid crash");
        } else {
            RCLCPP_INFO(logger_, "[Retreat] Trajectory points: %zu", trajectory_msg.joint_trajectory.points.size());
            moveit::planning_interface::MoveGroupInterface::Plan plan;
            plan.trajectory_ = trajectory_msg;
            try {
                auto result = move_group_->execute(plan);
                if (result != moveit::core::MoveItErrorCode::SUCCESS) {
                    RCLCPP_INFO(logger_, "[Retreat] Retreat execution returned error code: %d.", result.val);
                    // Check TCP z in link_base before failing; succeed if already above threshold
                    try {
                        auto tf_after = tf_buffer_->lookupTransform(base_frame, tcp_frame, tf2::TimePointZero);
                        const double z_threshold_link_base = -0.05;
                        const double tcp_z = tf_after.transform.translation.z;
                        if (tcp_z > z_threshold_link_base) {
                            RCLCPP_INFO(logger_, "[Retreat] TCP z %.3f > %.3f in %s after execute error; returning SUCCESS",
                                        tcp_z, z_threshold_link_base, base_frame.c_str());
                            return BT::NodeStatus::SUCCESS;
                        }
                    } catch (const tf2::TransformException& ex) {
                        RCLCPP_WARN(logger_, "[Retreat] TF check after execute error failed: %s", ex.what());
                    }
                    return BT::NodeStatus::FAILURE;
                }
            } catch (const std::exception &e) {
                RCLCPP_ERROR(logger_, "[Retreat] Exception during execute: %s", e.what());
            }
        }
    }

    RCLCPP_INFO(logger_, "[Retreat] Retreat succeeded (policy: success unless suction wait fails or gripper unavailable)");

    /*
    // Attach collision object to TCP using earlier bbox_dimensions if desired
    geometry_msgs::msg::Pose attached_pose_obj_tcp;
    geometry_msgs::msg::Vector3 obj_dims;
    auto pose_ok = getInput("attached_pose", attached_pose_obj_tcp);
    // Read from BT blackboard a shared bbox_dimensions if wired in
    auto dims_ok = getInput("bbox_dimensions", obj_dims);
    if (pose_ok && dims_ok) {
        // Invert T_obj_tcp to get T_tcp_obj (pose of object in TCP frame)
        Eigen::Isometry3d T_obj_tcp = Eigen::Isometry3d::Identity();
        T_obj_tcp.translation() = Eigen::Vector3d(attached_pose_obj_tcp.position.x,
                                                  attached_pose_obj_tcp.position.y,
                                                  attached_pose_obj_tcp.position.z);
        Eigen::Quaterniond q_obj_tcp(attached_pose_obj_tcp.orientation.w,
                                     attached_pose_obj_tcp.orientation.x,
                                     attached_pose_obj_tcp.orientation.y,
                                     attached_pose_obj_tcp.orientation.z);
        T_obj_tcp.linear() = q_obj_tcp.normalized().toRotationMatrix();
        Eigen::Isometry3d T_tcp_obj = T_obj_tcp.inverse();

        // Describe the object relative to link_tcp and attach
        moveit_msgs::msg::CollisionObject obj;
        obj.header.frame_id = "link_tcp";
        obj.id = "attached_object";
        obj.operation = obj.ADD;
        shape_msgs::msg::SolidPrimitive prim;
        prim.type = shape_msgs::msg::SolidPrimitive::BOX;
        prim.dimensions = {obj_dims.x, obj_dims.y, obj_dims.z};
        geometry_msgs::msg::Pose obj_pose_tcp;
        obj_pose_tcp.position.x = T_tcp_obj.translation().x();
        obj_pose_tcp.position.y = T_tcp_obj.translation().y();
        obj_pose_tcp.position.z = T_tcp_obj.translation().z();
        Eigen::Quaterniond q_tcp_obj(T_tcp_obj.linear());
        obj_pose_tcp.orientation.x = q_tcp_obj.x();
        obj_pose_tcp.orientation.y = q_tcp_obj.y();
        obj_pose_tcp.orientation.z = q_tcp_obj.z();
        obj_pose_tcp.orientation.w = q_tcp_obj.w();
        obj.primitives.push_back(prim);
        obj.primitive_poses.push_back(obj_pose_tcp);

        moveit_msgs::msg::AttachedCollisionObject aco;
        aco.link_name = "link_tcp";
        aco.object = obj;
        // Optionally set touch links to avoid needless collisions
        // aco.touch_links = {"link_tcp"};

        moveit_msgs::msg::PlanningScene ps_attach;
        ps_attach.is_diff = true;
        ps_attach.robot_state.is_diff = true;
        ps_attach.robot_state.attached_collision_objects = {aco};
        planning_scene_pub_->publish(ps_attach);
        RCLCPP_INFO(logger_, "[Retreat] Attached collision object (TCP frame) dims [%.3f, %.3f, %.3f]", obj_dims.x, obj_dims.y, obj_dims.z);
    } else {
        RCLCPP_WARN(logger_, "[Retreat] attached_pose/bbox_dimensions not available on blackboard; skipping attach.");
    }
    */
    return BT::NodeStatus::SUCCESS;
}



// This version includes a control loop to request grasps, wait for input, and execute plans.

#include <chrono>
#include <memory>
#include <thread>
#include <iostream>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>

#include "rclcpp/rclcpp.hpp"
#include "moveit/move_group_interface/move_group_interface.h"
#include "moveit/planning_scene_interface/planning_scene_interface.h"
#include "moveit/planning_scene_monitor/planning_scene_monitor.h"
#include "moveit_msgs/msg/collision_object.hpp"
#include "shape_msgs/msg/solid_primitive.hpp"
#include "geometry_msgs/msg/pose_array.hpp"
#include "moveit_msgs/msg/display_trajectory.hpp"
#include "moveit/robot_model_loader/robot_model_loader.h"
#include "moveit/planning_scene/planning_scene.h"
#include "rclcpp_action/rclcpp_action.hpp"
#include "moveit_pick_place/action/generate_grasps.hpp"
#include "moveit_pick_place/action/prompt.hpp"
#include "std_msgs/msg/empty.hpp"
#include "std_msgs/msg/int32.hpp"
#include "sensor_msgs/msg/joint_state.hpp"
#include "std_srvs/srv/set_bool.hpp"
#include <moveit/robot_trajectory/robot_trajectory.h>
#include <moveit/trajectory_processing/iterative_time_parameterization.h>
#include "xarm_msgs/msg/robot_msg.hpp"
#include "xarm_msgs/srv/call.hpp"
#include "xarm_msgs/srv/set_int16.hpp"
#include <vision_msgs/msg/detection2_d_array.hpp>
#include <numeric>
#include <cmath>
#include <limits>
#include <string>
#include <unordered_set>

using namespace std::chrono_literals;

class PickPlaceNode : public rclcpp::Node
{
public:
    using GenerateGrasps = moveit_pick_place::action::GenerateGrasps;
    using GoalHandleGenerateGrasps = rclcpp_action::ClientGoalHandle<GenerateGrasps>;
    using Prompt = moveit_pick_place::action::Prompt;

    PickPlaceNode() : Node("pick_place_node")
    {
        this->declare_parameter("prompt_user", true);
        prompt_user_ = this->get_parameter("prompt_user").as_bool();

        move_group_ = std::make_shared<moveit::planning_interface::MoveGroupInterface>(rclcpp::Node::SharedPtr(this), "xarm6");
        planning_scene_interface_ = std::make_shared<moveit::planning_interface::PlanningSceneInterface>();
        move_group_->setMaxVelocityScalingFactor(0.5);
        move_group_->setMaxAccelerationScalingFactor(0.5);
        move_group_->setPlanningTime(1.0);
        move_group_->setEndEffectorLink("link_eef");

        robot_model_loader_ = std::make_shared<robot_model_loader::RobotModelLoader>(rclcpp::Node::SharedPtr(this), "robot_description");
        robot_model_ = robot_model_loader_->getModel();

        display_pub_ = this->create_publisher<moveit_msgs::msg::DisplayTrajectory>("/display_planned_path", 10);
        grasp_client_ = rclcpp_action::create_client<GenerateGrasps>(this, "generate_grasps");
        prompt_client_ = rclcpp_action::create_client<Prompt>(this, "prompt");

        gripper_client_ = this->create_client<std_srvs::srv::SetBool>("gripper_control");
        clean_error_client_ = this->create_client<xarm_msgs::srv::Call>("/xarm/clean_error");
        set_mode_client_ = this->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_mode");
        set_state_client_ = this->create_client<xarm_msgs::srv::SetInt16>("/xarm/set_state");

        detection_sub_ = this->create_subscription<vision_msgs::msg::Detection2DArray>(
            "/detections", 1,
            [this](vision_msgs::msg::Detection2DArray::SharedPtr msg) {
                std::lock_guard<std::mutex> lock(det_mutex_);
                if (msg->detections.empty()) {
                    latest_det_bbox_.reset();
                    latest_det_id_.reset();
                } else {
                    auto max_it = std::max_element(
                        msg->detections.begin(), msg->detections.end(),
                        [](const auto &a, const auto &b) {
                            return a.bbox.center.position.x < b.bbox.center.position.x;
                        });
                    latest_det_bbox_ = max_it->bbox;
                    latest_det_id_ = max_it->results.empty() ? "" : max_it->results[0].hypothesis.class_id;
                    latest_det_time_ = msg->header.stamp;
                }
            });
        
        gripper_sub_ = this->create_subscription<std_msgs::msg::Int32>("/suction_cup_analog_value", 1, 
            [this](std_msgs::msg::Int32::SharedPtr msg) {
                std::lock_guard<std::mutex> lock(suction_mutex_);
                suction_cup_analog_value_ = msg->data;
                // latest_suction_value_time_ = this->get_clock()->now();
            });

        joint_states_sub_ = this->create_subscription<sensor_msgs::msg::JointState>(
            "/xarm/joint_states", 1, 
            [this](sensor_msgs::msg::JointState::SharedPtr msg) {
                double sum_sq = std::accumulate(
                    msg->effort.begin(), msg->effort.end(), 0.0,
                    [](double acc, double e) { return acc + e * e; });

                joint_effort_magnitude_ = std::sqrt(sum_sq);
                //if (baseline_joint_effort_magnitude_ < 100000) {
                // RCLCPP_INFO(this->get_logger(), "%.3f, %.3f", baseline_joint_effort_magnitude_, joint_effort_magnitude_);
                //}
                // if (joint_effort_magnitude_ > 2 * baseline_joint_effort_magnitude_) {
                //     move_group_->stop();
                }
            );

        robot_states_sub_ = this->create_subscription<xarm_msgs::msg::RobotMsg>(
            "/xarm/robot_states", 1, 
            [this](xarm_msgs::msg::RobotMsg::SharedPtr msg) {
                controller_error_ = (msg->err != 0);
            }
        );

        while (!grasp_client_->wait_for_action_server(1s) && rclcpp::ok()) {
            RCLCPP_INFO(this->get_logger(), "Waiting for grasp action server...");
        }

        while (!prompt_client_->wait_for_action_server(std::chrono::seconds(5)) && rclcpp::ok()) {
            RCLCPP_ERROR(this->get_logger(), "Waiting for prompt terminal UI...");
        }

        while (!gripper_client_->wait_for_service(1s) && rclcpp::ok()) {
            RCLCPP_WARN(this->get_logger(), "Waiting for gripper_control service...");
        }

        addDishwasherCollisionBox();
        addFrameCollisionBox();
        baseline_joint_effort_magnitude_ = std::numeric_limits<double>::infinity();;
        suction_cup_analog_value_ = 0;
        // latest_suction_value_time_ = this->get_clock()->now();
    }

    void run()
    {
        while (rclcpp::ok()) {

            RCLCPP_INFO(this->get_logger(), "Moving to initial pose.");
               
            while (!moveToInitialPose() && rclcpp::ok()) {
                cleanError();
            }
            
            // if (prompt_user_) {
            //     if (!prompt("Ready to pick a dish...", 30, true)) {
            //         continue;
            //     }
            // }
            // else {
            rclcpp::Time initial_pose_time = this->now();
            
            auto goal_msg = GenerateGrasps::Goal();
            while (rclcpp::ok()) {
                RCLCPP_INFO(this->get_logger(), "Waiting for new detections");
                {
                    std::lock_guard<std::mutex> lock(det_mutex_);
                    if ((latest_det_time_ >= initial_pose_time) && latest_det_bbox_.has_value()) {
                        goal_msg.bbox = latest_det_bbox_.value();
                        selected_det_id_ = latest_det_id_.value();
                        RCLCPP_INFO(this->get_logger(), "Selected %s", selected_det_id_);
                        break;
                    }
                }
                rclcpp::sleep_for(std::chrono::milliseconds(100));
            }
            // }

            auto grasp_poses_opt = requestGrasps(goal_msg);
            if (!grasp_poses_opt) {
                RCLCPP_WARN(this->get_logger(), "Skipping iteration due to grasp request failure.");
                continue;
            }

            bool pick_motion_success = planAndExecuteGrasps(grasp_poses_opt.value());
            if (!pick_motion_success)
                continue;

            setSuction(true);

            poke();

            rclcpp::sleep_for(std::chrono::milliseconds(500));

            if (!retreat()) {
                cleanError();
            }

            if (!waitForSuction(5)) {
                RCLCPP_INFO(this->get_logger(), "Releasing suction.");
                setSuction(false);
                continue;
            }

            int bin_id = 0;
            if (!round.count(selected_det_id_)) {
                bin_id = 1;
            }
            
            while (!moveToAboveBinPose(bin_id) && rclcpp::ok()) {
                cleanError();
            }
            bool place_motion_success = descendToBin(bin_id);
            if (!place_motion_success) {
                prompt("Cannot place safely. Press continue when you are ready to take the dish away...", -1);
            }
            setSuction(false);

            while (!moveToAboveBinPose(bin_id) && rclcpp::ok()) {
                cleanError();
            }
        }
        
    }

private:
    void addDishwasherCollisionBox()
    {
        moveit_msgs::msg::CollisionObject box;
        box.header.frame_id = move_group_->getPlanningFrame();
        box.id = "dishwasher";

        shape_msgs::msg::SolidPrimitive primitive;
        primitive.type = primitive.BOX;
        primitive.dimensions = {1.0, 0.8, 0.85};

        geometry_msgs::msg::Pose box_pose;
        box_pose.position.x = 0.55;
        box_pose.position.y = 0;
        box_pose.position.z = -0.575;
        tf2::Quaternion q;
        q.setRPY(0, 0, 0);
        box_pose.orientation = tf2::toMsg(q);

        box.primitives.push_back(primitive);
        box.primitive_poses.push_back(box_pose);
        box.operation = box.ADD;

        planning_scene_interface_->applyCollisionObjects({box});
    }

    void addFrameCollisionBox()
    {
        moveit_msgs::msg::CollisionObject box;
        box.header.frame_id = move_group_->getPlanningFrame();
        box.id = "frame";

        shape_msgs::msg::SolidPrimitive primitive;
        primitive.type = primitive.BOX;
        primitive.dimensions = {0.8, 1.2, 0.95};

        geometry_msgs::msg::Pose box_pose;
        box_pose.position.x = -0.4;
        box_pose.position.y = 0;
        box_pose.position.z = -0.5;
        tf2::Quaternion q;
        q.setRPY(0, 0, 0);
        box_pose.orientation = tf2::toMsg(q);

        box.primitives.push_back(primitive);
        box.primitive_poses.push_back(box_pose);
        box.operation = box.ADD;
        planning_scene_interface_->applyCollisionObjects({box});

        moveit_msgs::msg::CollisionObject bin;
        bin.header.frame_id = move_group_->getPlanningFrame();
        bin.id = "bin";

        primitive.type = primitive.BOX;
        primitive.dimensions = {0.02, 0.4, .12};

        geometry_msgs::msg::Pose bin_pose;
        bin_pose.position.x = 0.0;
        bin_pose.position.y = -0.3;
        bin_pose.position.z = 0.06;
        bin_pose.orientation = tf2::toMsg(q);

        bin.primitives.push_back(primitive);
        bin.primitive_poses.push_back(bin_pose);
        bin.operation = bin.ADD;

        planning_scene_interface_->applyCollisionObjects({bin});
    }

    bool moveToInitialPose()
    {
        geometry_msgs::msg::Pose target_pose;
        target_pose.position.x = 0.4;
        target_pose.position.y = 0.0;
        target_pose.position.z = 0.6;
        target_pose.orientation.x = 1;
        target_pose.orientation.y = 0;
        target_pose.orientation.z = 0;
        target_pose.orientation.w = 0;

        move_group_->setPoseTarget(target_pose);
        moveit::planning_interface::MoveGroupInterface::Plan plan;
        if (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS) {
            auto result = move_group_->move();
            if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                RCLCPP_INFO(this->get_logger(), "Move to initial pose succeeded.");
                return true;
            } else {
                RCLCPP_ERROR(this->get_logger(), "Move to initial pose execution failed with error code: %d", result.val);
                return false;
            }
        }
        else {
            return false;
        }
    }

    bool moveToAboveBinPose(const int bin_id)
    {   
        double bin_x = -0.4;
        double bin_y = -0.4;
        if (bin_id == 1) {
            bin_y = -0.1;
        }

        geometry_msgs::msg::Pose target_pose;
        target_pose.position.x = bin_x - 0.02 * place_count_[bin_id];
        target_pose.position.y = bin_y;
        target_pose.position.z = 0.4;
        target_pose.orientation.x = 1;
        target_pose.orientation.y = 0;
        target_pose.orientation.z = 0;
        target_pose.orientation.w = 0;

        move_group_->setPoseTarget(target_pose);
        moveit::planning_interface::MoveGroupInterface::Plan plan;
        if (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS) {
            auto result = move_group_->move();
            if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                RCLCPP_INFO(this->get_logger(), "Move to pre-place pose succeeded.");
                return true;
            } else {
                RCLCPP_ERROR(this->get_logger(), "Move to pre-place pose execution failed with error code: %d", result.val);
                return false;
            }
        }
        else {
            return false;
        }
    }

    bool waitForSuction(const int timeout)
    {
        auto start_time = this->get_clock()->now();
        suction_cup_analog_value_ = 0;
        rclcpp::Rate rate(50);  // check at 50 Hz
        while (rclcpp::ok()) {
            {
                std::lock_guard<std::mutex> lock(suction_mutex_);
                if (suction_cup_analog_value_ > 0) {
                    break;
                }
            }
            if ((this->get_clock()->now() - start_time).seconds() > timeout) {
                RCLCPP_WARN(this->get_logger(), "Suction cup attachment timed out.");
                return false;
            }
            rate.sleep();
        }

        RCLCPP_INFO(this->get_logger(), "Suction cup attached.");
        return true;

        // RCLCPP_INFO(this->get_logger(), "Received suction cup value 0, assumming attached.");
        // return true;
    }

    /* Return true if motion is executed even if there is a collision
       Return false if motion planning fails or the collision error cannot be cleared*/
    
    bool descendToBin(const int bin_id)
    {
        std::vector<geometry_msgs::msg::Pose> waypoints;
        geometry_msgs::msg::Pose start_pose = move_group_->getCurrentPose().pose;

        geometry_msgs::msg::Pose target_pose = start_pose;
        target_pose.position.z -= 0.27 - place_count_[bin_id] * 0.03;
        waypoints.push_back(target_pose);

        moveit_msgs::msg::RobotTrajectory trajectory_msg;
        const double eef_step = 0.01;        // Step size in meters
        const double jump_threshold = 0.0;   // Disable jump detection

        double fraction = move_group_->computeCartesianPath(
            waypoints, eef_step, jump_threshold, trajectory_msg);

        if (fraction > 0.99) {
            RCLCPP_INFO(this->get_logger(), "Descend cartesian path computed successfully (%.2f%%)", fraction * 100.0);

            // Time-parameterize the trajectory
            robot_trajectory::RobotTrajectory rt(
                move_group_->getRobotModel(),
                move_group_->getName());
            rt.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);

            trajectory_processing::IterativeParabolicTimeParameterization iptp;
            const double velocity_scaling = 0.1;
            const double acceleration_scaling = 0.1;
            if (!iptp.computeTimeStamps(rt, velocity_scaling, acceleration_scaling)) {
                RCLCPP_ERROR(this->get_logger(), "Time parameterization failed.");
                return false;
            }

            // Convert back to RobotTrajectory msg
            rt.getRobotTrajectoryMsg(trajectory_msg);

            moveit::planning_interface::MoveGroupInterface::Plan plan;
            plan.trajectory_ = trajectory_msg;

            baseline_joint_effort_magnitude_ = joint_effort_magnitude_;
            auto result = move_group_->execute(plan);
            baseline_joint_effort_magnitude_ = std::numeric_limits<double>::infinity();;
            place_count_[bin_id]++;
            if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                RCLCPP_INFO(this->get_logger(), "Descend to bin succeeded.");
                return true;
            } else {
                RCLCPP_ERROR(this->get_logger(), "Descend to bin execution failed with error code: %d", result.val);
                return cleanError();
            }
        } else {
            RCLCPP_WARN(this->get_logger(), "Descend cartesian path planning failed or incomplete (%.2f%%)", fraction * 100.0);
            return false;
        }
    }

    bool poke()
    {
        std::vector<geometry_msgs::msg::Pose> waypoints;
        geometry_msgs::msg::Pose start_pose = move_group_->getCurrentPose().pose;
        tf2::Transform tf_pose;
        tf2::fromMsg(start_pose, tf_pose);
        tf2::Vector3 offset(0, 0, 0.03);
        tf_pose.setOrigin(tf_pose * offset);
        geometry_msgs::msg::Pose poke_pose;
        poke_pose.position.x = tf_pose.getOrigin().x();
        poke_pose.position.y = tf_pose.getOrigin().y();
        poke_pose.position.z = tf_pose.getOrigin().z();
        poke_pose.orientation = tf2::toMsg(tf_pose.getRotation());
        waypoints.push_back(poke_pose);

        moveit_msgs::msg::RobotTrajectory trajectory_msg;
        const double eef_step = 0.01;        // Step size in meters
        const double jump_threshold = 0.0;   // Disable jump detection

        double fraction = move_group_->computeCartesianPath(
            waypoints, eef_step, jump_threshold, trajectory_msg);

        if (fraction > 0.99) {
            RCLCPP_INFO(this->get_logger(), "Poke cartesian path computed successfully (%.2f%%)", fraction * 100.0);

            // Time-parameterize the trajectory
            robot_trajectory::RobotTrajectory rt(
                move_group_->getRobotModel(),
                move_group_->getName());
            rt.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);

            trajectory_processing::IterativeParabolicTimeParameterization iptp;
            const double velocity_scaling = 0.1;
            const double acceleration_scaling = 0.1;
            if (!iptp.computeTimeStamps(rt, velocity_scaling, acceleration_scaling)) {
                RCLCPP_ERROR(this->get_logger(), "Time parameterization failed.");
                return false;
            }

            // Convert back to RobotTrajectory msg
            rt.getRobotTrajectoryMsg(trajectory_msg);

            moveit::planning_interface::MoveGroupInterface::Plan plan;
            plan.trajectory_ = trajectory_msg;

            auto result = move_group_->execute(plan);
            if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                RCLCPP_INFO(this->get_logger(), "Poke succeeded.");
                return true;
            } else {
                RCLCPP_ERROR(this->get_logger(), "Poke failed with error code: %d", result.val);
                return cleanError();
            }
        } else {
            RCLCPP_WARN(this->get_logger(), "Poke cartesian path planning failed or incomplete (%.2f%%)", fraction * 100.0);
            return false;
        }

    }

    bool retreat()
    {
        std::vector<geometry_msgs::msg::Pose> waypoints;
        geometry_msgs::msg::Pose start_pose = move_group_->getCurrentPose().pose;
        geometry_msgs::msg::Pose retreat_pose = start_pose;
        retreat_pose.position.x += 0.03;
        retreat_pose.position.z += 0.1;
        waypoints.push_back(retreat_pose);

        moveit_msgs::msg::RobotTrajectory trajectory_msg;
        const double eef_step = 0.01;        // Step size in meters
        const double jump_threshold = 0.0;   // Disable jump detection

        double fraction = move_group_->computeCartesianPath(
            waypoints, eef_step, jump_threshold, trajectory_msg);

        if (fraction > 0.99) {
            RCLCPP_INFO(this->get_logger(), "retreat cartesian path computed successfully (%.2f%%)", fraction * 100.0);

            // Time-parameterize the trajectory
            robot_trajectory::RobotTrajectory rt(
                move_group_->getRobotModel(),
                move_group_->getName());
            rt.setRobotTrajectoryMsg(*move_group_->getCurrentState(), trajectory_msg);

            trajectory_processing::IterativeParabolicTimeParameterization iptp;
            const double velocity_scaling = 0.1;
            const double acceleration_scaling = 0.1;
            if (!iptp.computeTimeStamps(rt, velocity_scaling, acceleration_scaling)) {
                RCLCPP_ERROR(this->get_logger(), "Time parameterization failed.");
                return false;
            }

            // Convert back to RobotTrajectory msg
            rt.getRobotTrajectoryMsg(trajectory_msg);

            moveit::planning_interface::MoveGroupInterface::Plan plan;
            plan.trajectory_ = trajectory_msg;

            auto result = move_group_->execute(plan);
            if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                RCLCPP_INFO(this->get_logger(), "Retreat succeeded.");
                return true;
            } else {
                RCLCPP_ERROR(this->get_logger(), "Retreat failed with error code: %d", result.val);
                return false;
            }
        } else {
            RCLCPP_WARN(this->get_logger(), "Retreat cartesian path planning failed or incomplete (%.2f%%)", fraction * 100.0);
            return false;
        }

    }

    bool prompt(const std::string &prompt, const int timeout = -1, const bool default_response = false)
    {
        auto goal_msg = Prompt::Goal();
        goal_msg.prompt = prompt;

        auto goal_future = prompt_client_->async_send_goal(goal_msg, rclcpp_action::Client<Prompt>::SendGoalOptions());

        auto goal_handle = goal_future.get();
        if (!goal_handle) {
            RCLCPP_ERROR(this->get_logger(), "Goal was rejected by server");
            return default_response;
        }

        if (timeout < 0) {
            goal_future.wait();
        }
        else {
            auto status = goal_future.wait_for(std::chrono::seconds(timeout));
            if (status != std::future_status::ready)
                return default_response;
        }
        
        auto result_future = prompt_client_->async_get_result(goal_handle);
        auto wrapped_result = result_future.get();

        if (wrapped_result.code == rclcpp_action::ResultCode::SUCCEEDED) {
            RCLCPP_INFO(this->get_logger(), "Result: %s",
                wrapped_result.result->proceed ? "CONTINUE" : "RESET");

            return wrapped_result.result->proceed;
        } else {
            RCLCPP_ERROR(this->get_logger(), "Action failed or canceled");
            return default_response;
        }

    }

    std::optional<geometry_msgs::msg::PoseArray> requestGrasps(const GenerateGrasps::Goal goal_msg)
    {
        std::optional<geometry_msgs::msg::PoseArray> grasp_result;
        std::mutex result_mutex;
        std::condition_variable result_cv;
        
        auto send_goal_options = rclcpp_action::Client<GenerateGrasps>::SendGoalOptions();

        send_goal_options.result_callback = [&](const GoalHandleGenerateGrasps::WrappedResult &result) {
            if (result.code == rclcpp_action::ResultCode::SUCCEEDED) {
                {
                    std::lock_guard<std::mutex> lock(result_mutex);
                    grasp_result = result.result->poses;
                }
                result_cv.notify_one();
            } else {
                RCLCPP_ERROR(this->get_logger(), "Grasp generation failed or was canceled.");
            }
        };

        grasp_client_->async_send_goal(goal_msg, send_goal_options);

        // Wait until the callback notifies us
        std::unique_lock<std::mutex> lock(result_mutex);
        if (!result_cv.wait_for(lock, std::chrono::seconds(5), [&] { return grasp_result.has_value(); })) {
            RCLCPP_ERROR(this->get_logger(), "Timed out waiting for grasp result.");
            return std::nullopt;
        }

        return grasp_result;
    }

    bool planAndExecuteGrasps(const geometry_msgs::msg::PoseArray &msg)
    {
        RCLCPP_INFO(this->get_logger(), "In execute grasps");
        const auto* joint_model_group = robot_model_->getJointModelGroup("xarm6");
        moveit::core::RobotState state(robot_model_);

        for (size_t i = 0; i < msg.poses.size(); ++i) {
            
            geometry_msgs::msg::Pose pose = msg.poses[i];

            tf2::Transform tf_pose;
            tf2::fromMsg(pose, tf_pose);
            tf2::Vector3 offset(0, 0, -0.11);
            tf_pose.setOrigin(tf_pose * offset);
            geometry_msgs::msg::Pose pose_approach;
            pose_approach.position.x = tf_pose.getOrigin().x();
            pose_approach.position.y = tf_pose.getOrigin().y();
            pose_approach.position.z = tf_pose.getOrigin().z();
            pose_approach.orientation = tf2::toMsg(tf_pose.getRotation());

            RCLCPP_INFO(this->get_logger(), "%.2f, %.2f, %.2f", pose_approach.position.x, pose_approach.position.y, pose_approach.position.z);

            // if (!state.setFromIK(joint_model_group, pose_approach, 0.05)) {
            //     RCLCPP_INFO(this->get_logger(), "Grasp pose not reachable by IK");
            //     continue;
            // }

            move_group_->setPoseTarget(pose_approach);
            moveit::planning_interface::MoveGroupInterface::Plan plan;
            if (move_group_->plan(plan) == moveit::core::MoveItErrorCode::SUCCESS) {
                publishTrajectory(plan);
                if ((!prompt_user_) || prompt("Found plan. Ready to execute pick...", 15, true)) {
                    auto result = move_group_->execute(plan);
                    if (result == moveit::core::MoveItErrorCode::SUCCESS) {
                        RCLCPP_INFO(this->get_logger(), "Dish approach succeeded.");
                        return true;
                    } else {
                        RCLCPP_ERROR(this->get_logger(), "Dish approach failed with error code: %d", result.val);
                        return false;
                    }
                }
                return false;
            }
        }
        return false;
    }

    void setSuction(const bool activate) {
        auto request = std::make_shared<std_srvs::srv::SetBool::Request>();
        request->data = activate;

        auto result_future = gripper_client_->async_send_request(request,
            [](rclcpp::Client<std_srvs::srv::SetBool>::SharedFuture result) {
                std::cout << result.get()->message << std::endl;
            });
    }

    bool cleanError() {
        RCLCPP_INFO(this->get_logger(), "Attempting to clean error.");
        auto clean_error_request = std::make_shared<xarm_msgs::srv::Call::Request>();

        auto result_future = clean_error_client_->async_send_request(clean_error_request);

        if (result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
            auto response = result_future.get();
            if (response->ret == 0) {
                RCLCPP_INFO(this->get_logger(), "Successfully cleaned error.");
            } else {
                RCLCPP_WARN(this->get_logger(), "Failed to clean error: code %d", response->ret);
                return false;
            }
        } else {
            RCLCPP_ERROR(this->get_logger(), "Timeout while waiting for clean_error service.");
            return false;
        }

        auto set_mode_request = std::make_shared<xarm_msgs::srv::SetInt16::Request>();
        set_mode_request->data = 1;
        auto set_mode_result_future = set_mode_client_->async_send_request(set_mode_request);

        if (set_mode_result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
            auto response = set_mode_result_future.get();
            if (response->ret == 0) {
                RCLCPP_INFO(this->get_logger(), "Successfully set mode.");
            } else {
                RCLCPP_WARN(this->get_logger(), "Failed to set mode: code %d", response->ret);
                return false;
            }
        } else {
            RCLCPP_ERROR(this->get_logger(), "Timeout while waiting for set_mode service.");
            return false;
        }

        auto set_state_request = std::make_shared<xarm_msgs::srv::SetInt16::Request>();
        set_state_request->data = 0;
        auto set_state_result_future = set_state_client_->async_send_request(set_state_request);

        if (set_state_result_future.wait_for(std::chrono::seconds(10)) == std::future_status::ready) {
            auto response = set_state_result_future.get();
            if (response->ret == 0) {
                RCLCPP_INFO(this->get_logger(), "Successfully set state.");
            } else {
                RCLCPP_WARN(this->get_logger(), "Failed to set state: code %d", response->ret);
                return false;
            }
        } else {
            RCLCPP_ERROR(this->get_logger(), "Timeout while waiting for set_state service.");
            return false;
        }

        if (!controller_error_) {
            RCLCPP_INFO(this->get_logger(), "Successfully reset.");
            return true;
        }
        else{
            RCLCPP_ERROR(this->get_logger(), "Could not reset after error.");
            return false;
        }
    }

    void publishTrajectory(const moveit::planning_interface::MoveGroupInterface::Plan &plan)
    {
        moveit_msgs::msg::DisplayTrajectory display_trajectory;
        display_trajectory.trajectory_start = plan.start_state_;
        display_trajectory.trajectory.push_back(plan.trajectory_);
        display_pub_->publish(display_trajectory);
    }

    std::shared_ptr<moveit::planning_interface::MoveGroupInterface> move_group_;
    std::shared_ptr<moveit::planning_interface::PlanningSceneInterface> planning_scene_interface_;

    rclcpp::Publisher<moveit_msgs::msg::DisplayTrajectory>::SharedPtr display_pub_;

    rclcpp_action::Client<GenerateGrasps>::SharedPtr grasp_client_;
    rclcpp_action::Client<Prompt>::SharedPtr prompt_client_;

    rclcpp::Client<std_srvs::srv::SetBool>::SharedPtr gripper_client_;
    rclcpp::Client<xarm_msgs::srv::Call>::SharedPtr clean_error_client_;
    rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_mode_client_;
    rclcpp::Client<xarm_msgs::srv::SetInt16>::SharedPtr set_state_client_;

    rclcpp::Subscription<vision_msgs::msg::Detection2DArray>::SharedPtr detection_sub_;
    rclcpp::Subscription<std_msgs::msg::Int32>::SharedPtr gripper_sub_;
    rclcpp::Subscription<sensor_msgs::msg::JointState>::SharedPtr joint_states_sub_;
    rclcpp::Subscription<xarm_msgs::msg::RobotMsg>::SharedPtr robot_states_sub_;

    std::shared_ptr<robot_model_loader::RobotModelLoader> robot_model_loader_;
    moveit::core::RobotModelPtr robot_model_;
    planning_scene::PlanningScenePtr planning_scene_;

    std::optional<vision_msgs::msg::BoundingBox2D> latest_det_bbox_;
    std::optional<std::string> latest_det_id_;
    std::string selected_det_id_;
    int suction_cup_analog_value_;

    rclcpp::Time latest_det_time_;
    // rclcpp::Time latest_suction_value_time_;

    std::vector<int> place_count_ = std::vector<int>(2);
    double joint_effort_magnitude_;
    double baseline_joint_effort_magnitude_;
    bool controller_error_;

    bool prompt_user_;
    std::mutex det_mutex_;
    std::mutex suction_mutex_;
    // const std::vector<std::string> labels = {
    //     "small plate", "bowl", "fillet rectangle", "large round", "large rectangle", "saucer"
    // };

    const std::unordered_set<std::string> round = {"bowl", "large round", "saucer"};
};

int main(int argc, char ** argv)
{
    rclcpp::init(argc, argv);
    auto node = std::make_shared<PickPlaceNode>();
    std::thread loop_thread([&]() { node->run(); });
    rclcpp::spin(node);
    loop_thread.join();
    rclcpp::shutdown();
    return 0;
}

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <vision_msgs/msg/detection2_d_array.hpp>
#include <geometry_msgs/msg/pose_array.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <geometry_msgs/msg/vector3.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <std_msgs/msg/bool.hpp>
#include <atomic>
#include <cv_bridge/cv_bridge.h>
#include <message_filters/subscriber.h>
#include <message_filters/sync_policies/approximate_time.h>
#include <message_filters/synchronizer.h>
#include <mutex>
#include <chrono>

#include <tf2_ros/transform_listener.h>
#include <tf2_ros/buffer.h>
#include <tf2_eigen/tf2_eigen.hpp>

#include <opencv2/opencv.hpp>
#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <rclcpp_action/rclcpp_action.hpp>

#include <grasp_tracker/action/get_grasp_candidates.hpp>
#include <grasp_tracker/action/track_grasp.hpp>

#include <ament_index_cpp/get_package_share_directory.hpp>
#include <grasp_tracker/fp_interface.hpp>
#include <detection_6d_foundationpose/mesh_loader.hpp>
#include <visualization_msgs/msg/marker.hpp>
#include <visualization_msgs/msg/marker_array.hpp>

#include <grasp_tracker/rgbd_ring.hpp>
#include <grasp_tracker/motion_detector.hpp>
#include <grasp_tracker/fp_tracker.hpp>
#include <grasp_tracker/depth_ops.hpp>
#include <grasp_tracker/candidates.hpp>

class GraspTrackerNode : public rclcpp::Node
{
public:
    using GetGraspCandidates = grasp_tracker::action::GetGraspCandidates;
    using TrackGrasp = grasp_tracker::action::TrackGrasp;
    using GoalHandle = rclcpp_action::ServerGoalHandle<GetGraspCandidates>;
    using TrackGoalHandle = rclcpp_action::ServerGoalHandle<TrackGrasp>;
    using SyncPolicy = message_filters::sync_policies::ApproximateTime<
        vision_msgs::msg::Detection2DArray,
        sensor_msgs::msg::Image,
        sensor_msgs::msg::Image>;

    GraspTrackerNode() : Node("grasp_tracker_node"), tf_buffer_(this->get_clock()), tf_listener_(tf_buffer_)
    {
        this->declare_parameter("voxel_size", 0.005);
        this->declare_parameter("arm_base_height", 1.01);
        // this->declare_parameter("min_height", 0.78);
        this->declare_parameter("min_height", 0.89);
        this->declare_parameter("base_frame", "link_base");
        this->declare_parameter("camera_name", "camera");
        this->declare_parameter("camera_frame", "_color_optical_frame");
        this->declare_parameter("sync_queue_size", 5);
        this->declare_parameter("sync_time_tolerance", 0.1);

        base_frame = this->get_parameter("base_frame").as_string();
        camera_name = this->get_parameter("camera_name").as_string();
        camera_frame = camera_name + this->get_parameter("camera_frame").as_string();

        z_filter_height = this->get_parameter("min_height").as_double() - this->get_parameter("arm_base_height").as_double();

        while (rclcpp::ok() && (!tf_buffer_._frameExists(camera_frame) || !tf_buffer_.canTransform(base_frame, camera_frame, tf2::TimePointZero, tf2::durationFromSec(1.0)))) {
            RCLCPP_WARN(this->get_logger(), "Waiting for transform");
            rclcpp::sleep_for(std::chrono::milliseconds(500));
        }

        // Camera info subscriber
        caminfo_sub_ = this->create_subscription<sensor_msgs::msg::CameraInfo>(
            "/camera/" + camera_name + "/aligned_depth_to_color/camera_info", 10,
            [this](sensor_msgs::msg::CameraInfo::SharedPtr msg) {
                fx_ = msg->k[0]; fy_ = msg->k[4]; cx_ = msg->k[2]; cy_ = msg->k[5];
                if (!foundationpose_initialized_) {
                    Eigen::Matrix3f K;
                    K.setZero();
                    K(0, 0) = static_cast<float>(fx_);
                    K(1, 1) = static_cast<float>(fy_);
                    K(0, 2) = static_cast<float>(cx_);
                    K(1, 2) = static_cast<float>(cy_);
                    K(2, 2) = 1.0f;

                    std::string pkg_root;
                    try {
                        pkg_root = ament_index_cpp::get_package_share_directory("grasp_tracker");
                    } catch (const std::exception &e) {
                        RCLCPP_ERROR(this->get_logger(), "Failed to get package share directory: %s", e.what());
                        return;
                    }

                    foundationpose_ = std::make_unique<::grasp_tracker::FoundationPoseInterface>();
                    if (foundationpose_->Initialize(pkg_root, K)) {
                        foundationpose_initialized_ = true;
                        RCLCPP_INFO(this->get_logger(), "FoundationPose interface initialized (meshes/models from %s)", pkg_root.c_str());
                    } else {
                        foundationpose_.reset();
                        RCLCPP_ERROR(this->get_logger(), "Failed to initialize FoundationPose interface");
                    }
                }
            });

        // Set up synchronized subscribers
        int sync_queue_size = this->get_parameter("sync_queue_size").as_int();
        double sync_time_tolerance = this->get_parameter("sync_time_tolerance").as_double();

        // Create message filter subscribers
        detection_sub_.subscribe(this, "/detections");
        depth_sub_.subscribe(this, "/camera/" + camera_name + "/aligned_depth_to_color/image_raw");
        color_sub_.subscribe(this, "/camera/" + camera_name + "/color/image_raw");

        // Configure synchronizer
        sync_ = std::make_shared<message_filters::Synchronizer<SyncPolicy>>(
            SyncPolicy(sync_queue_size), detection_sub_, depth_sub_, color_sub_);
        
        sync_->setMaxIntervalDuration(rclcpp::Duration::from_seconds(sync_time_tolerance));
        
        sync_->registerCallback(
            std::bind(&GraspTrackerNode::detection_depth_callback, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));

        // Publishers
        image_pub_ = this->create_publisher<sensor_msgs::msg::Image>("/target_object/suction_candidates_image", 10);
        inlier_cloud_pub_ = this->create_publisher<sensor_msgs::msg::PointCloud2>("/target_object/inlier_plane", 10);
        pose_pub_ = this->create_publisher<geometry_msgs::msg::PoseArray>("/target_object/suction_poses", 10);
        grasp_pose_pub_ = this->create_publisher<geometry_msgs::msg::PoseStamped>("/target_object/grasp_pose", 10);
        fp_marker_pub_ = this->create_publisher<visualization_msgs::msg::Marker>("/foundationpose/marker", 10);
        fp_axes_pub_ = this->create_publisher<visualization_msgs::msg::MarkerArray>("/foundationpose/axes", 10);
        target_z_pub_ = this->create_publisher<visualization_msgs::msg::Marker>("/target_object/target_z", 10);
        attached_sub_ = this->create_subscription<std_msgs::msg::Bool>(
            "/target_object/attached", 10,
            [this](std_msgs::msg::Bool::SharedPtr msg){
                if (msg->data) {
                    last_attached_time_sec_.store(this->now().seconds(), std::memory_order_relaxed);
                }
                attached_.store(msg->data, std::memory_order_relaxed);
            }
        );

        // Action servers
        get_grasp_candidates_server_ = rclcpp_action::create_server<GetGraspCandidates>(
            this,
            "get_grasp_candidates",
            std::bind(&GraspTrackerNode::handle_goal, this, std::placeholders::_1, std::placeholders::_2),
            std::bind(&GraspTrackerNode::handle_cancel, this, std::placeholders::_1),
            std::bind(&GraspTrackerNode::handle_accepted, this, std::placeholders::_1));

        track_grasp_server_ = rclcpp_action::create_server<TrackGrasp>(
            this,
            "track_grasp",
            std::bind(&GraspTrackerNode::handle_track_goal, this, std::placeholders::_1, std::placeholders::_2),
            std::bind(&GraspTrackerNode::handle_track_cancel, this, std::placeholders::_1),
            std::bind(&GraspTrackerNode::handle_track_accepted, this, std::placeholders::_1));
 
        RCLCPP_INFO(this->get_logger(), "Action servers ready: get_grasp_candidates, track_grasp.");
    }

private:
    grasp_tracker::RgbdRing ring_;
    std::optional<geometry_msgs::msg::PoseArray> last_fp_bbox_poses_;
    
    // Remember last successful Register result
    std::optional<Eigen::Matrix4f> last_register_pose_;
    std::string last_register_class_id_;
    rclcpp::Time last_register_stamp_;

    
    
    // Synchronized callback for depth and detection messages
    void detection_depth_callback(const vision_msgs::msg::Detection2DArray::ConstSharedPtr& detection_msg,
                                  const sensor_msgs::msg::Image::ConstSharedPtr& depth_msg,
                                  const sensor_msgs::msg::Image::ConstSharedPtr& color_msg)
    {
        // Enqueue synchronized RGB-D into buffer
        ring_.pushFrameToBuffer(depth_msg->header, color_msg, depth_msg);
        if (detection_msg->detections.empty()) {
            RCLCPP_DEBUG(this->get_logger(), "No detections in synchronized message");
            return;
        }

        // Store the latest synchronized data
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            // Keep previous before overwriting
            previous_depth_image_ = latest_depth_image_;
            latest_depth_image_ = depth_msg;
            latest_color_image_ = color_msg;
            // Store all detections and bboxes
            latest_detections_.assign(detection_msg->detections.begin(), detection_msg->detections.end());
            latest_bboxes_.clear();
            latest_bboxes_.reserve(latest_detections_.size());
            for (const auto& det : latest_detections_) {
                latest_bboxes_.push_back(det.bbox);
            }
            latest_detection_timestamp_ = detection_msg->header.stamp;
            
            // Notify waiting threads that new data is available
            data_cv_.notify_one();
        }

    }

    rclcpp_action::GoalResponse handle_goal(const rclcpp_action::GoalUUID &, std::shared_ptr<const GetGraspCandidates::Goal>) {
        return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
    }

    rclcpp_action::CancelResponse handle_cancel(const std::shared_ptr<GoalHandle>) {
        return rclcpp_action::CancelResponse::ACCEPT;
    }

    void handle_accepted(const std::shared_ptr<GoalHandle> goal_handle) {
        // Increment generation to signal new get_grasp_candidates goal has started
        get_candidates_generation_.fetch_add(1, std::memory_order_relaxed);
        std::thread{std::bind(&GraspTrackerNode::execute, this, goal_handle)}.detach();
    }

    rclcpp_action::GoalResponse handle_track_goal(const rclcpp_action::GoalUUID &, std::shared_ptr<const TrackGrasp::Goal> goal) {
        RCLCPP_INFO(this->get_logger(), "track_grasp goal received: grasp_id=%u", goal->grasp_id);
        return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
    }

    rclcpp_action::CancelResponse handle_track_cancel(const std::shared_ptr<TrackGoalHandle>) {
        return rclcpp_action::CancelResponse::ACCEPT;
    }

    void handle_track_accepted(const std::shared_ptr<TrackGoalHandle> goal_handle) {
        std::thread{std::bind(&GraspTrackerNode::execute_track, this, goal_handle)}.detach();
    }

    void execute_track(const std::shared_ptr<TrackGoalHandle> goal_handle) {
        auto goal = goal_handle->get_goal();
        auto result = std::make_shared<TrackGrasp::Result>();
        // Profiling: record when the track goal was accepted and track first frame latency
        auto total_start_time = std::chrono::high_resolution_clock::now();
        rclcpp::Time track_goal_time = this->now();
        bool first_post_goal_frame_latency_logged = false;
        bool first_pose_publish_logged = false;
        RCLCPP_INFO(this->get_logger(), "[track_grasp][profile] Goal accepted at t=%.6f (ROS time seconds)", track_goal_time.seconds());
        // Verify we have previously computed poses
        geometry_msgs::msg::PoseArray last;
        geometry_msgs::msg::Pose ref;
        bool have_last = false;
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            have_last = last_poses_.has_value() && !last_poses_->poses.empty();
            if (have_last) {
                last = *last_poses_;
            }
        }

        const uint32_t index = goal->grasp_id;
        if (have_last) {
            if (index >= last.poses.size()) {
                RCLCPP_WARN(this->get_logger(), "[track_grasp] Requested grasp index %u out of range (size=%zu)", index, last.poses.size());
                result->success = false;
                goal_handle->abort(result);
                return;
            }
            ref = last.poses[index];
        } else {
            // Set ref to current pose of TCP in base frame
            RCLCPP_WARN(this->get_logger(), "[track_grasp] No previously computed grasp poses available; using current TCP pose as reference");
            try {
                geometry_msgs::msg::TransformStamped tf_tcp_to_base = tf_buffer_.lookupTransform(base_frame, "link_tcp", tf2::TimePointZero, tf2::durationFromSec(0.5));
                ref.position.x = tf_tcp_to_base.transform.translation.x;
                ref.position.y = tf_tcp_to_base.transform.translation.y;
                ref.position.z = tf_tcp_to_base.transform.translation.z;
                ref.orientation = tf_tcp_to_base.transform.rotation;
            } catch (const std::exception& e) {
                RCLCPP_ERROR(this->get_logger(), "[track_grasp] Failed to get current TCP pose for reference: %s", e.what());
                result->success = false;
                goal_handle->abort(result);
                return;
            }
        }

        // Reset attached flag for this tracking session
        attached_.store(false, std::memory_order_relaxed);
        // Capture current generation to detect newer get_grasp_candidates goals
        const uint64_t my_generation = get_candidates_generation_.load(std::memory_order_relaxed);
        // Long-running loop: recompute and publish until attached or cancel/failure/new get goal
        double last_depth_time_sec = 0.0;
        size_t consecutive_failures = 0;
        const size_t max_failures = 5;
        // Determine assumed belt velocity along +X of base
        const bool moving_assumed = last_moving_.value_or(false);
        const double v_belt = moving_assumed ? 0.04 : 0.0; // m/s
        // Kalman filter parameters (tunable)
        double Qx = 1e-4;   // process noise for x
        double Rx = 1e-3;   // measurement noise for x
        double Qy = 1e-4;   // process noise for y (random walk)
        double Ry = 2e-3;   // measurement noise for y
        double Qz = 1e-5;   // process noise for z (very small updates)
        double Rz = 5e-3;   // measurement noise for z (larger to keep small updates)
        double ori_alpha = 0.2; // orientation smoothing factor per update
        // Initialize filter state on first valid measurement
        bool filter_initialized = false;
        double fx_x = 0.0, fy_y = 0.0, fz_z = 0.0; // filtered positions
        double Px = 1e-3, Py = 1e-3, Pz = 1e-3;    // uncertainties
        geometry_msgs::msg::Quaternion qf{};        // filtered orientation
        auto quat_norm = [](const geometry_msgs::msg::Quaternion& q) {
            double n = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
            geometry_msgs::msg::Quaternion out = q;
            if (n > 1e-9) { out.x/=n; out.y/=n; out.z/=n; out.w/=n; }
            else { out.w = 1.0; out.x = out.y = out.z = 0.0; }
            return out;
        };
        auto quat_angle = [&](const geometry_msgs::msg::Quaternion& a_in, const geometry_msgs::msg::Quaternion& b_in) {
            auto a = quat_norm(a_in);
            auto b = quat_norm(b_in);
            double dot = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
            dot = std::fabs(dot);
            if (dot > 1.0) dot = 1.0;
            return 2.0 * std::acos(dot);
        };

        // Start time of this tracking session
        double start_time_sec = this->now().seconds();
        // Treat frames strictly newer than goal accept time as fresh
        last_depth_time_sec = track_goal_time.seconds();

        // Skip re-register; prediction is applied per-frame before Track
        size_t track_loop_iter = 0;
        // Pre-process: advance last_register_pose_ using frames already in the ring up to now, to account for camera movement
        // if (foundationpose_initialized_ && foundationpose_ && last_register_pose_.has_value() && !last_register_class_id_.empty()) {
        //     try {
        //         const auto frames = ring_.copyFrames();
        //         int steps = 0;
        //         Eigen::Matrix4f prev_pose_cam = *last_register_pose_;
        //         Eigen::Matrix4f cur_pose_cam;
        //         for (const auto &f : frames) {
        //             rclcpp::Time ts(f.header.stamp);
        //             // Skip frames already tracked during get_grasp_candidates
        //             if (last_fp_track_stamp_.has_value() && ts <= last_fp_track_stamp_.value()) continue;
        //             if (ts <= last_register_stamp_) continue;
        //             bool ok = foundationpose_->Track(f.rgb, f.depth_m, prev_pose_cam, last_register_class_id_, cur_pose_cam);
        //             if (!ok) { break; }
        //             prev_pose_cam = cur_pose_cam;
        //             steps++;
        //             RCLCPP_INFO(this->get_logger(), "[track_grasp][init] current position: %.3f, %.3f, %.3f", prev_pose_cam(0, 3), prev_pose_cam(1, 3), prev_pose_cam(2, 3));
        //         }
        //         if (steps > 0) {
        //             last_register_pose_ = prev_pose_cam;
        //             // Set to time of last processed frame
        //             for (auto it = frames.rbegin(); it != frames.rend(); ++it) {
        //                 if (rclcpp::Time(it->header.stamp) > last_register_stamp_) {
        //                     last_register_stamp_ = it->header.stamp;
        //                     break;
        //                 }
        //             }
        //             last_fp_track_stamp_ = last_register_stamp_;
        //             RCLCPP_INFO(this->get_logger(), "[track_grasp][init] Advanced last_register by %d frame(s) before loop", steps);
        //         }
        //     } catch (const std::exception &e) {
        //         RCLCPP_WARN(this->get_logger(), "[track_grasp][init] Preprocess FP track error: %s", e.what());
        //     }
        // }
        while (rclcpp::ok() && !goal_handle->is_canceling()) {
            auto loop_start_time = std::chrono::high_resolution_clock::now();
            // Abort if a new get_grasp_candidates goal has been received
            if (get_candidates_generation_.load(std::memory_order_relaxed) != my_generation) {
                RCLCPP_WARN(this->get_logger(), "[track_grasp] New get_grasp_candidates goal received. Aborting track.");
                result->success = false;
                goal_handle->abort(result);
                return;
            }
            if (attached_.load(std::memory_order_relaxed) && (last_attached_time_sec_.load(std::memory_order_relaxed) > start_time_sec)) {
                RCLCPP_INFO(this->get_logger(), "[track_grasp] Object attached. Succeeding track action.");
                // Populate attached result pose (link_tcp in object frame) and object dimensions
                geometry_msgs::msg::Pose attached_pose;

                // Default dimensions if mesh loader is unavailable
                float dim_x = 0.1f, dim_y = 0.1f, dim_z = 0.05f;
                if (foundationpose_initialized_ && foundationpose_) {
                    try {
                        const auto &loaders = foundationpose_->GetMeshLoaders();
                        for (const auto &ml : loaders) {
                            if (ml && ml->GetName() == last_register_class_id_) {
                                const Eigen::Vector3f dims = ml->GetObjectDimension();
                                dim_x = dims.x(); dim_y = dims.y(); dim_z = dims.z();
                                break;
                            }
                        }
                    } catch (const std::exception &e) {
                        RCLCPP_WARN(this->get_logger(), "[track_grasp] Failed to get mesh loader dims: %s", e.what());
                    }
                }

                bool pose_set = false;
                if (last_register_pose_.has_value() && !last_register_class_id_.empty()) {
                    // Use the most recent FP tracked/registered pose to compute link_tcp in object frame
                    try {
                        rclcpp::Time ref_stamp = last_fp_track_stamp_.has_value() ? last_fp_track_stamp_.value() : last_register_stamp_;
                        geometry_msgs::msg::TransformStamped tf_tcp_from_cam = tf_buffer_.lookupTransform("link_tcp", camera_frame, ref_stamp, tf2::durationFromSec(0.2));
                        Eigen::Isometry3f T_tcp_cam = tf2::transformToEigen(tf_tcp_from_cam.transform).cast<float>();
                        Eigen::Isometry3f C_T_Obj = Eigen::Isometry3f::Identity();
                        C_T_Obj.matrix() = last_register_pose_.value();
                        // T_obj_tcp = (C_T_Obj)^{-1} * (C_T_tcp)
                        Eigen::Isometry3f C_T_tcp = T_tcp_cam.inverse();
                        Eigen::Isometry3f T_obj_tcp = C_T_Obj.inverse() * C_T_tcp;
                        // Fill pose (link_tcp in object frame)
                        attached_pose.position.x = T_obj_tcp.translation().x();
                        attached_pose.position.y = T_obj_tcp.translation().y();
                        attached_pose.position.z = T_obj_tcp.translation().z();
                        Eigen::Quaternionf q(T_obj_tcp.linear());
                        attached_pose.orientation.x = q.x();
                        attached_pose.orientation.y = q.y();
                        attached_pose.orientation.z = q.z();
                        attached_pose.orientation.w = q.w();
                        pose_set = true;
                    } catch (const std::exception &e) {
                        RCLCPP_WARN(this->get_logger(), "[track_grasp] Failed to compute attached pose from FP: %s", e.what());
                    }
                }

                if (!pose_set) {
                    // Plane segmentation fallback: assume link_tcp lies at (0, 0, -size_z/2) in object frame
                    attached_pose.position.x = 0.0;
                    attached_pose.position.y = 0.0;
                    attached_pose.position.z = -0.5 * static_cast<double>(dim_z);
                    attached_pose.orientation.x = 0.0;
                    attached_pose.orientation.y = 0.0;
                    attached_pose.orientation.z = 0.0;
                    attached_pose.orientation.w = 1.0;
                }

                result->attached_pose = attached_pose;
                result->success = true;
                RCLCPP_INFO(this->get_logger(),
                            "[track_grasp] Attached result: pose (obj->tcp) pos = [%.3f, %.3f, %.3f], ori (x,y,z,w) = [%.3f, %.3f, %.3f, %.3f]",
                            attached_pose.position.x,
                            attached_pose.position.y,
                            attached_pose.position.z,
                            attached_pose.orientation.x,
                            attached_pose.orientation.y,
                            attached_pose.orientation.z,
                            attached_pose.orientation.w);
                goal_handle->succeed(result);
                return;
            }

            sensor_msgs::msg::Image::ConstSharedPtr depth_now;
            sensor_msgs::msg::Image::ConstSharedPtr color_now;
            vision_msgs::msg::BoundingBox2D chosen_bbox;
            {
                std::unique_lock<std::mutex> lock(data_mutex_);
                if (!latest_depth_image_ || latest_bboxes_.empty()) {
                    continue;
                }
                double depth_sec = latest_depth_image_->header.stamp.sec + latest_depth_image_->header.stamp.nanosec * 1e-9;
                if (depth_sec <= last_depth_time_sec) {
                    continue;
                }
                depth_now = latest_depth_image_;
                color_now = latest_color_image_;
                // Mark this frame as processed to avoid reuse
                last_depth_time_sec = depth_sec;
            }

            // Log latency from goal acceptance to first depth frame whose header time is after the goal time
            if (!first_post_goal_frame_latency_logged && depth_now) {
                rclcpp::Time depth_stamp(depth_now->header.stamp);
                if (depth_stamp > track_goal_time) {
                    rclcpp::Duration latency = depth_stamp - track_goal_time;
                    RCLCPP_INFO(this->get_logger(), "[track_grasp][latency] First post-goal depth frame latency: %.3f ms (depth=%.6f, goal=%.6f)",
                                latency.seconds() * 1000.0,
                                depth_stamp.seconds(),
                                track_goal_time.seconds());
                    first_post_goal_frame_latency_logged = true;
                }
            }
            
            geometry_msgs::msg::PoseArray recomputed_poses;
            bool used_fp_tracking = false;
            if (foundationpose_initialized_ && foundationpose_ && last_register_pose_.has_value() && !last_register_class_id_.empty()) {
                try {
                    // FP Track only new frames since the last track update; or just track the most recent frame
                    Eigen::Matrix4f prev_pose_cam = *last_register_pose_;
                    // Seed prev_pose_cam only on first iteration. Always re-express into current camera frame;
                    // apply -X translation only if the belt is moving.
                    if (track_loop_iter == 0) {
                        try {
                            // Compute reference time and transform using the last known camera pose timestamp
                            rclcpp::Time now_stamp(depth_now->header.stamp);
                            rclcpp::Time ref_stamp = last_fp_track_stamp_.has_value() ? last_fp_track_stamp_.value() : last_register_stamp_;
                            RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] now_stamp=%.3f, last_fp_track_stamp_=%.3f, last_register_stamp_=%.3f", now_stamp.seconds(), last_fp_track_stamp_.has_value() ? last_fp_track_stamp_.value().seconds() : -1.0, last_register_stamp_.seconds());
                            geometry_msgs::msg::TransformStamped tf_bc_ref = tf_buffer_.lookupTransform(base_frame, camera_frame, ref_stamp, tf2::durationFromSec(0.1));
                            Eigen::Isometry3d B_T_C_ref = tf2::transformToEigen(tf_bc_ref.transform);
                            // Convert last_register_pose_ (camera at ref time) to base at ref time
                            Eigen::Isometry3f C_T_Obj = Eigen::Isometry3f::Identity();
                            C_T_Obj.matrix() = prev_pose_cam;
                            Eigen::Isometry3f B_T_Cf_ref = B_T_C_ref.cast<float>();
                            Eigen::Isometry3f B_T_Obj = B_T_Cf_ref * C_T_Obj;
                            // Advance along -X in base by v * dt; v=0.04 m/s if moving else 0
                            double dt_sec = std::max(0.0, (now_stamp - ref_stamp).seconds());
                            // Clamp dt to avoid overshoot on large gaps
                            dt_sec = std::min(dt_sec, 5.0);
                            double v_belt = last_moving_.value_or(false) ? 0.04 : 0.0;
                            float dx = static_cast<float>(-v_belt * dt_sec);
                            B_T_Obj.translation().x() += dx;
                            // Transform back to current camera frame using the latest transform (camera moved)
                            geometry_msgs::msg::TransformStamped tf_bc_now = tf_buffer_.lookupTransform(base_frame, camera_frame, now_stamp, tf2::durationFromSec(0.1));
                            Eigen::Isometry3f B_T_Cf_now = tf2::transformToEigen(tf_bc_now.transform).cast<float>();
                            Eigen::Isometry3f C_T_Bf_now = B_T_Cf_now.inverse();
                            Eigen::Isometry3f C_T_Obj_pred = C_T_Bf_now * B_T_Obj;
                            prev_pose_cam = C_T_Obj_pred.matrix();
                            RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] Seed prev_pose_cam (first iter) with dt=%.3f s, v=%.3f, dx=%.3f", dt_sec, v_belt, static_cast<double>(dx));
                            RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] prev_pose_cam=%.3f, %.3f, %.3f, %.3f, %.3f, %.3f", prev_pose_cam(0, 3), prev_pose_cam(1, 3), prev_pose_cam(2, 3), prev_pose_cam(0, 0), prev_pose_cam(1, 1), prev_pose_cam(2, 2));
                        } catch (const std::exception &e) {
                            RCLCPP_WARN(this->get_logger(), "[track_grasp][FP] Prediction failed: %s", e.what());
                        }
                    }
                    rclcpp::Time target_stamp(depth_now->header.stamp);
                    const auto frames = ring_.copyFrames();
                    int steps = 0;
                    Eigen::Matrix4f final_pose_cam = prev_pose_cam;
                    // Track only the fresh synchronized current frame
                    Eigen::Matrix4f cur_pose_cam;
                    bool ok = false;
                    try {
                        cv_bridge::CvImagePtr color_ptr = cv_bridge::toCvCopy(color_now, "rgb8");
                        cv::Mat rgb = color_ptr->image;
                        cv_bridge::CvImagePtr depth_ptr = cv_bridge::toCvCopy(depth_now, depth_now->encoding);
                        cv::Mat depth_mm = depth_ptr->image;
                        cv::Mat depth_m;
                        depth_mm.convertTo(depth_m, CV_32FC1, 1.0 / 1000.0);
                        ok = foundationpose_->Track(rgb, depth_m, prev_pose_cam, last_register_class_id_, cur_pose_cam);
                    } catch (const std::exception &e) {
                        RCLCPP_WARN(this->get_logger(), "[track_grasp][FP] cv_bridge conversion failed: %s", e.what());
                        ok = false;
                    }
                    if (ok) {
                        final_pose_cam = cur_pose_cam;
                        steps = 1;
                        RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] Tracked on current synchronized frame ts=%.3f", rclcpp::Time(depth_now->header.stamp).seconds());
                        // Record last tracked timestamp for next dt prediction
                        last_fp_track_stamp_ = depth_now->header.stamp;
                    } else {
                        RCLCPP_WARN(this->get_logger(), "[track_grasp][FP] Track failed on current synchronized frame ts=%.3f", rclcpp::Time(depth_now->header.stamp).seconds());
                    }
                    // Choose pose source: new tracked pose, or (first iter) last tracked pose; else wait
                    Eigen::Matrix4f pose_for_patch_cam;
                    bool have_pose_for_patch = false;
                    if (steps > 0) {
                        pose_for_patch_cam = final_pose_cam;
                        have_pose_for_patch = true;
                    } else if (track_loop_iter == 0) {
                        pose_for_patch_cam = prev_pose_cam;
                        have_pose_for_patch = true;
                        RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] Using last tracked pose for sampling (first iteration)");
                    } else {
                        RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] No new frame to track; waiting for next frame");
                        continue;
                    }
                    // Build patch from chosen pose and sample
                    std::shared_ptr<detection_6d::BaseMeshLoader> chosen_loader;
                    const auto &loaders = foundationpose_->GetMeshLoaders();
                    for (const auto &ml : loaders) { if (ml && ml->GetName() == last_register_class_id_) { chosen_loader = ml; break; } }
                    if (chosen_loader && have_pose_for_patch) {
                        auto patch = grasp_tracker::build_patch_from_fp_result(pose_for_patch_cam, chosen_loader, camera_frame, depth_now->header.stamp, base_frame, tf_buffer_, true, this->get_logger());
                        // Publish FP bbox + axes visualization during tracking
                        grasp_tracker::FpViz viz(fp_marker_pub_, fp_axes_pub_);
                        viz.publishFoundationPoseVisualization(pose_for_patch_cam, depth_now->header, camera_frame, chosen_loader);
                        // Sanity check: ensure center z >= z_filter_height, else fallback
                        bool use_fp_patch = true;
                        try {
                            geometry_msgs::msg::TransformStamped tf_F_to_base = tf_buffer_.lookupTransform(base_frame, patch.frame.frame_id, tf2::TimePointZero);
                            Eigen::Isometry3d B_T_F = tf2::transformToEigen(tf_F_to_base.transform);
                            Eigen::Isometry3f B_T_Pc = B_T_F.cast<float>() * patch.F_T_P;
                            if (B_T_Pc.translation().z() < static_cast<float>(z_filter_height - 0.02)) {
                                use_fp_patch = false;
                                RCLCPP_INFO(this->get_logger(), "[track_grasp][FP] Patch center below z_filter_height (%.3f < %.3f). Falling back to plane segmentation.", B_T_Pc.translation().z(), z_filter_height - 0.02);
                            }
                        } catch (...) {}
                        if (use_fp_patch) {
                            recomputed_poses = grasp_tracker::sample_poses_from_patch(patch, base_frame, tf_buffer_, this->get_logger(), z_filter_height, last_register_class_id_);
                            used_fp_tracking = !recomputed_poses.poses.empty();
                            if (steps > 0) {
                                // Update last_register_pose_/stamp to this tracked frame
                                last_register_pose_ = pose_for_patch_cam;
                                last_register_stamp_ = target_stamp;
                            }
                        }
                    }
                } catch (const std::exception &e) {
                    RCLCPP_WARN(this->get_logger(), "[track_grasp] FP tracking error: %s", e.what());
                }
            }
            if (!used_fp_tracking) {
                RCLCPP_INFO(this->get_logger(), "[track_grasp] Falling back to plane segmentation");
                // Select bbox closest to the extension of link_tcp (0,0,0.03) in base frame
                try {
                    geometry_msgs::msg::TransformStamped tf_cam_to_base = tf_buffer_.lookupTransform(base_frame, camera_frame, tf2::TimePointZero);
                    geometry_msgs::msg::TransformStamped tf_tcp_to_base = tf_buffer_.lookupTransform(base_frame, "link_tcp", tf2::TimePointZero);
                    Eigen::Affine3d T_cam_to_base = tf2::transformToEigen(tf_cam_to_base.transform);
                    Eigen::Affine3d T_tcp_to_base = tf2::transformToEigen(tf_tcp_to_base.transform);
                    // Target point: 5 cm along +Z of tcp
                    Eigen::Vector4d tcp_tip_tcp(0.0, 0.0, 0.05, 1.0);
                    Eigen::Vector4d tcp_tip_base = T_tcp_to_base.matrix() * tcp_tip_tcp;
                    Eigen::Vector3d target_base(tcp_tip_base.x(), tcp_tip_base.y(), tcp_tip_base.z());

                    cv_bridge::CvImageConstPtr cv_ptr = cv_bridge::toCvShare(depth_now, depth_now->encoding);
                    const cv::Mat& depth_img = cv_ptr->image; // expect 16UC1 in millimeters
                    double best_dist2 = std::numeric_limits<double>::infinity();
                    bool found_any = false;
                    const Eigen::Vector3d origin_base = T_cam_to_base.translation();
                    const Eigen::Matrix3d R_cam_to_base = T_cam_to_base.linear();

                    for (const auto& bb : latest_bboxes_) {
                        int u = static_cast<int>(std::round(bb.center.position.x));
                        int v = static_cast<int>(std::round(bb.center.position.y));
                        u = std::clamp(u, 0, depth_img.cols - 1);
                        v = std::clamp(v, 0, depth_img.rows - 1);
                        // Average a small 3x3 window for robustness
                        int u0 = std::max(0, u - 1), u1 = std::min(depth_img.cols - 1, u + 1);
                        int v0 = std::max(0, v - 1), v1 = std::min(depth_img.rows - 1, v + 1);
                        double sum_z = 0.0; int count_z = 0;
                        for (int yy = v0; yy <= v1; ++yy) {
                            const uint16_t* row = depth_img.ptr<uint16_t>(yy);
                            for (int xx = u0; xx <= u1; ++xx) {
                                uint16_t dmm = row[xx];
                                if (dmm > 0) { sum_z += static_cast<double>(dmm) * 0.001; ++count_z; }
                            }
                        }

                        Eigen::Vector3d pt_base_d;
                        bool have_pt = false;
                        if (count_z > 0) {
                            double z_cam = sum_z / static_cast<double>(count_z);
                            double x_cam = (static_cast<double>(u) - cx_) * z_cam / fx_;
                            double y_cam = (static_cast<double>(v) - cy_) * z_cam / fy_;
                            Eigen::Vector3d pt_cam(x_cam, y_cam, z_cam);
                            pt_base_d = R_cam_to_base * pt_cam + origin_base;
                            have_pt = true;
                        } else {
                            // Fallback: deproject ray to plane z = z_filter_height in base frame
                            Eigen::Vector3d dir_cam((static_cast<double>(u) - cx_) / fx_,
                                                    (static_cast<double>(v) - cy_) / fy_,
                                                    1.0);
                            Eigen::Vector3d dir_base = R_cam_to_base * dir_cam;
                            double denom = dir_base.z();
                            if (std::abs(denom) >= 1e-6) {
                                double t = (z_filter_height - origin_base.z()) / denom;
                                if (t > 0.0) {
                                    pt_base_d = origin_base + t * dir_base;
                                    have_pt = true;
                                }
                            }
                        }

                        if (!have_pt) continue;

                        double dist2 = (pt_base_d - target_base).squaredNorm();
                        if (dist2 < best_dist2) {
                            best_dist2 = dist2;
                            chosen_bbox = bb;
                            found_any = true;
                        }
                    }
                    if (!found_any) {
                        // No valid deprojection; wait for next frame
                        continue;
                    }
                } catch (const std::exception& e) {
                    RCLCPP_WARN(this->get_logger(), "[track_grasp] TF/depth processing error: %s", e.what());
                    continue;
                }
                recomputed_poses = grasp_tracker::compute_grasps(
                    depth_now,
                    chosen_bbox,
                    base_frame,
                    camera_frame,
                    fx_, fy_, cx_, cy_,
                    z_filter_height,
                    this->get_logger(),
                    tf_buffer_,
                    inlier_cloud_pub_,
                    image_pub_,
                    last_register_class_id_);
            }
            if (recomputed_poses.poses.empty()) {
                RCLCPP_WARN(this->get_logger(), "[track_grasp] No grasps found on current frame");
                if (++consecutive_failures >= max_failures) {
                    RCLCPP_ERROR(this->get_logger(), "[track_grasp] Reached max failures. Aborting.");
                    result->success = false;
                    goal_handle->abort(result);
                    return;
                }
                continue;
            }

            // Select best by orientation (tie-break by position)
            size_t best_i = 0;
            double best_ang = std::numeric_limits<double>::infinity();
            double best_pos = std::numeric_limits<double>::infinity();
            for (size_t i = 0; i < recomputed_poses.poses.size(); ++i) {
                const auto& p = recomputed_poses.poses[i];
                double ang = quat_angle(ref.orientation, p.orientation);
                double dx = p.position.x - ref.position.x;
                double dy = p.position.y - ref.position.y;
                double dz = p.position.z - ref.position.z;
                double pos = std::sqrt(dx*dx + dy*dy + dz*dz);
                if (ang < best_ang || (std::abs(ang - best_ang) < 1e-3 && pos < best_pos)) {
                    best_ang = ang;
                    best_pos = pos;
                    best_i = i;
                }
            }

            const auto& meas = recomputed_poses.poses[best_i];
            // Time delta from last update
            double t_meas = recomputed_poses.header.stamp.sec + recomputed_poses.header.stamp.nanosec * 1e-9;
            double dt = (last_filter_time_sec_ > 0.0) ? std::max(0.0, t_meas - last_filter_time_sec_) : 0.0;
            if (!filter_initialized) {
                fx_x = meas.position.x;
                fy_y = meas.position.y;
                fz_z = meas.position.z;
                Px = Py = Pz = 1e-3;
                qf = meas.orientation;
                filter_initialized = true;
            } else {
                // Predict
                double x_pred = fx_x + v_belt * dt;
                double y_pred = fy_y; // random walk
                double z_pred = fz_z; // random walk
                double Px_pred = Px + Qx;
                double Py_pred = Py + Qy;
                double Pz_pred = Pz + Qz;

                // Update X (with edge constraint)
                double Kx = Px_pred / (Px_pred + Rx);
                double x_update = meas.position.x - x_pred;
                
                /*
                // Check if object is occluded by suction cup (bottom of bbox Y > 475) to prevent positive X movement
                double bbox_bottom_y = chosen_bbox.center.position.y + chosen_bbox.size_y / 2.0;
                bool near_edge = (bbox_bottom_y > 360.0);
                
                if (near_edge && x_update > 0.0) {
                    // Prevent positive X movement when occluded by suction cup
                    x_update = 0.0;
                    RCLCPP_INFO(this->get_logger(), "[track_grasp] Occluded (bottom Y=%.1f), blocking positive X movement", bbox_bottom_y);
                }
                */
                fx_x = x_pred + Kx * x_update;
                Px = (1.0 - Kx) * Px_pred;
                
                // Log filtered x position
                RCLCPP_INFO(this->get_logger(), "[track_grasp] fx_x: %.3f (pred: %.3f, update: %.3f, Kx: %.3f)", 
                           fx_x, x_pred, x_update, Kx);
                
                // Update Y
                double Ky = Py_pred / (Py_pred + Ry);
                fy_y = y_pred + Ky * (meas.position.y - y_pred);
                Py = (1.0 - Ky) * Py_pred;
                // Update Z (small updates via larger Rz/small Qz)
                double Kz = Pz_pred / (Pz_pred + Rz);
                fz_z = z_pred + Kz * (meas.position.z - z_pred);
                Pz = (1.0 - Kz) * Pz_pred;
                // Orientation smoothing via slerp
                Eigen::Quaterniond qa(qf.w, qf.x, qf.y, qf.z);
                Eigen::Quaterniond qb(meas.orientation.w, meas.orientation.x, meas.orientation.y, meas.orientation.z);
                qa.normalize(); qb.normalize();
                Eigen::Quaterniond qn = qa.slerp(ori_alpha, qb);
                qf.w = qn.w(); qf.x = qn.x(); qf.y = qn.y(); qf.z = qn.z();
            }

            geometry_msgs::msg::PoseStamped grasp_pose;
            grasp_pose.header = recomputed_poses.header;
            grasp_pose.pose.position.x = fx_x;
            grasp_pose.pose.position.y = fy_y;
            grasp_pose.pose.position.z = fz_z;
            grasp_pose.pose.orientation = qf;
            grasp_pose_pub_->publish(grasp_pose);
            if (!first_pose_publish_logged) {
                first_pose_publish_logged = true;
                rclcpp::Time now_ros = this->now();
                rclcpp::Duration ros_latency = now_ros - track_goal_time;
                auto wall_now = std::chrono::high_resolution_clock::now();
                double wall_ms = std::chrono::duration<double, std::milli>(wall_now - total_start_time).count();
                RCLCPP_INFO(this->get_logger(), "[track_grasp][profile] First pose publish latency: %.3f ms (ROS), %.3f ms (wall)", ros_latency.seconds() * 1000.0, wall_ms);
            }
            consecutive_failures = 0;
            last_filter_time_sec_ = t_meas;

            auto loop_end_time = std::chrono::high_resolution_clock::now();
            auto loop_duration_us = std::chrono::duration_cast<std::chrono::microseconds>(loop_end_time - loop_start_time).count();
            RCLCPP_INFO(this->get_logger(), "[track_grasp][profile] Iteration time: %.3f ms", loop_duration_us / 1000.0);
            track_loop_iter++;
        }

        if (goal_handle->is_canceling()) {
            RCLCPP_WARN(this->get_logger(), "[track_grasp] Goal canceled by client");
            goal_handle->canceled(result);
            return;
        }

        // If loop exited without success or cancel, abort
        RCLCPP_ERROR(this->get_logger(), "[track_grasp] Exiting loop without success");
        result->success = false;
        goal_handle->abort(result);
    }

    void execute(const std::shared_ptr<GoalHandle> goal_handle) {
        auto goal = goal_handle->get_goal();
        auto result = std::make_shared<GetGraspCandidates::Result>();

        // Start profiling
        auto total_start_time = std::chrono::high_resolution_clock::now();
        auto data_wait_start_time = std::chrono::high_resolution_clock::now();

        // Clear any previous FP register state at the start of a new candidates request
        last_register_pose_.reset();
        last_register_class_id_.clear();
        last_fp_track_stamp_.reset();

        // Store the goal timestamp
        goal_timestamp_ = this->now();
        RCLCPP_DEBUG(this->get_logger(), "Action goal received at timestamp: %d.%d", 
                   goal_timestamp_->sec, goal_timestamp_->nanosec);

        // Wait for fresh synchronized data (after goal timestamp)
        sensor_msgs::msg::Image::ConstSharedPtr depth_msg;
        vision_msgs::msg::BoundingBox2D bbox;
        sensor_msgs::msg::Image::ConstSharedPtr prev_depth_msg;
        sensor_msgs::msg::Image::ConstSharedPtr color_msg;
        bool has_fresh_data = false;
        vision_msgs::msg::Detection2D selected_detection;
        bool have_selected_detection = false;
        
        const int timeout_seconds = 10; // 10 second timeout
        auto start_time = std::chrono::steady_clock::now();
        
        while (rclcpp::ok() && !goal_handle->is_canceling()) {
            std::unique_lock<std::mutex> lock(data_mutex_);
            
            // Check if we have data with timestamp after goal
            if (latest_depth_image_ && !latest_detections_.empty() && goal_timestamp_.has_value()) {
                auto depth_timestamp = latest_depth_image_->header.stamp;
                auto goal_time = goal_timestamp_.value();
                
                // Convert timestamps to seconds for comparison
                double depth_time_sec = depth_timestamp.sec + depth_timestamp.nanosec * 1e-9;
                double goal_time_sec = goal_time.sec + goal_time.nanosec * 1e-9;
                double det_time_sec = latest_detection_timestamp_.sec + latest_detection_timestamp_.nanosec * 1e-9;
                
                if (depth_time_sec > goal_time_sec) {
                    depth_msg = latest_depth_image_;
                    // Choose bottom-most detection once for this goal
                    if (!latest_detections_.empty()) {
                        const auto &dets = latest_detections_;
                        auto best_it = std::max_element(dets.begin(), dets.end(), [](const auto &a, const auto &b) {
                            double a_bottom_y = a.bbox.center.position.y + a.bbox.size_y / 2.0;
                            double b_bottom_y = b.bbox.center.position.y + b.bbox.size_y / 2.0;
                            return a_bottom_y < b_bottom_y;
                        });
                        if (best_it != dets.end()) {
                            selected_detection = *best_it;
                            bbox = selected_detection.bbox;
                            have_selected_detection = true;
                        }
                    }
                    prev_depth_msg = previous_depth_image_;
                    color_msg = latest_color_image_;
                    has_fresh_data = true;
                    double now_sec = std::chrono::duration_cast<std::chrono::duration<double>>(std::chrono::high_resolution_clock::now().time_since_epoch()).count();
                    double prev_depth_time_sec = (prev_depth_msg ? (prev_depth_msg->header.stamp.sec + prev_depth_msg->header.stamp.nanosec * 1e-9) : -1.0);
                    RCLCPP_INFO(this->get_logger(), "Found fresh synchronized data (now: %.3f, prev_depth: %.3f, depth: %.3f, detection: %.3f, goal: %.3f)", 
                               now_sec, prev_depth_time_sec, depth_time_sec, det_time_sec, goal_time_sec);
                    break;
                }
            }
            
            // Check timeout
            auto current_time = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(current_time - start_time);
            if (elapsed.count() >= timeout_seconds) {
                RCLCPP_WARN(this->get_logger(), "Timeout waiting for fresh synchronized data");
                break;
            }
            
            // Wait for new data with timeout
            auto timeout = std::chrono::seconds(1);
            if (data_cv_.wait_for(lock, timeout) == std::cv_status::timeout) {
                RCLCPP_DEBUG(this->get_logger(), "Waiting for fresh synchronized data...");
                continue;
            }
        }

        // End data waiting profiling
        auto data_wait_end_time = std::chrono::high_resolution_clock::now();
        auto data_wait_duration = std::chrono::duration_cast<std::chrono::microseconds>(data_wait_end_time - data_wait_start_time);
        RCLCPP_DEBUG(this->get_logger(), "Data waiting time: %.3f ms", data_wait_duration.count() / 1000.0);

        if (!has_fresh_data) {
            RCLCPP_WARN(this->get_logger(), "No fresh synchronized data available for action execution");
            goal_handle->abort(result);
            return;
        }

        // Determine class id for the selected detection (used by FP and segmentation paths)
        std::string class_id_selected;
        if (have_selected_detection && !selected_detection.results.empty()) {
            const auto &results = selected_detection.results;
            auto best_it = std::max_element(results.begin(), results.end(), [](const auto &a, const auto &b){
                return a.hypothesis.score < b.hypothesis.score;
            });
            class_id_selected = best_it->hypothesis.class_id;
        }
        // Remember the selected class id even if FP registration fails, so we can query mesh dims later
        last_register_class_id_ = class_id_selected;

        // Try FoundationPose registration first using 2D bbox as mask
        bool fp_register_ok = false;
        Eigen::Matrix4f fp_register_pose = Eigen::Matrix4f::Identity();
        std::shared_ptr<detection_6d::BaseMeshLoader> fp_chosen_loader;
        if (foundationpose_initialized_ && depth_msg && have_selected_detection) {
            last_register_pose_.reset();
            if (!class_id_selected.empty()) {
                try {
                    // Prepare inputs
                    cv_bridge::CvImagePtr depth_ptr = cv_bridge::toCvCopy(depth_msg, depth_msg->encoding);
                    cv::Mat depth_mm = depth_ptr->image;
                    cv::Mat depth_m;
                    depth_mm.convertTo(depth_m, CV_32FC1, 1.0 / 1000.0);
                    cv_bridge::CvImagePtr color_ptr = cv_bridge::toCvCopy(color_msg, "rgb8");
                    cv::Mat rgb = color_ptr->image;
                    cv::Mat mask = grasp_tracker::createMaskFromBbox(depth_m.size(), bbox);

                    // Register
                    Eigen::Matrix4f out_pose;
                    auto fp_start = std::chrono::steady_clock::now();
                    bool ok = foundationpose_->Register(rgb, depth_m, mask, class_id_selected, out_pose, 1);
                    auto fp_end = std::chrono::steady_clock::now();
                    double fp_ms = std::chrono::duration<double, std::milli>(fp_end - fp_start).count();
                    RCLCPP_INFO(this->get_logger(), "FoundationPose Register(class='%s') => %s (%.2f ms)", class_id_selected.c_str(), ok ? "success" : "failure", fp_ms);
                    if (ok) {
                        fp_register_ok = true;
                        fp_register_pose = out_pose;
                        // Choose mesh loader matching class_id if available
                        const auto &loaders = foundationpose_->GetMeshLoaders();
                        for (const auto &ml : loaders) {
                            if (ml && ml->GetName() == class_id_selected) { fp_chosen_loader = ml; break; }
                        }
                        // Remember register result for tracking
                        last_register_pose_ = out_pose;
                        last_register_class_id_ = class_id_selected;
                        last_register_stamp_ = depth_msg->header.stamp;
                        // Optional visualization of register
                        if (fp_chosen_loader) {
                            grasp_tracker::FpViz viz(fp_marker_pub_, fp_axes_pub_);
                            viz.publishFoundationPoseVisualization(out_pose, depth_msg->header, camera_frame, fp_chosen_loader);
                        }
                        // Initialize FP last-track stamp to the register stamp
                        last_fp_track_stamp_ = last_register_stamp_;
                    }
                } catch (const std::exception &e) {
                    RCLCPP_WARN(this->get_logger(), "FP register threw: %s", e.what());
                }
            } else {
                RCLCPP_WARN(this->get_logger(), "FoundationPose Register skipped: empty class_id");
            }
        } else {
            RCLCPP_WARN(this->get_logger(), "FoundationPose not initialized or missing data; skipping Register");
        }
        
        // Wait until latest depth image differs from the initial frame (or deadline)
        // Then compare previous vs latest frame
        sensor_msgs::msg::Image::ConstSharedPtr delayed_depth_msg;
        {
            const auto initial_stamp = depth_msg->header.stamp;
            std::unique_lock<std::mutex> lock(data_mutex_);
            auto ready_predicate = [&] {
                // Check 0.1s elapsed since initial
                bool time_ok = false;
                if (latest_depth_image_) {
                    rclcpp::Time latest(latest_depth_image_->header.stamp);
                    rclcpp::Time initial(initial_stamp);
                    time_ok = (latest - initial).seconds() >= 0.1;
                }
                // Check at least two frames after initial in the ring buffer
                size_t count_after = 0;
                for (const auto &f : ring_.copyFrames()) {
                    if (rclcpp::Time(f.header.stamp) > rclcpp::Time(initial_stamp)) {
                        if (++count_after >= 3) break;
                    }
                }
                bool frames_ok = (count_after >= 3);
                return time_ok && frames_ok;
            };
            auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
            data_cv_.wait_until(lock, deadline, ready_predicate);
            size_t count_after_debug = 0;
            for (const auto &f : ring_.copyFrames()) {
                if (rclcpp::Time(f.header.stamp) > rclcpp::Time(initial_stamp)) {
                    ++count_after_debug;
                }
            }
            RCLCPP_INFO(this->get_logger(), "frames count after initial: %zu", count_after_debug);
            delayed_depth_msg = latest_depth_image_;
        }
        double initial_depth_time_sec_log = (depth_msg ? (depth_msg->header.stamp.sec + depth_msg->header.stamp.nanosec * 1e-9) : -1.0);
        double delayed_depth_time_sec_log = (delayed_depth_msg ? (delayed_depth_msg->header.stamp.sec + delayed_depth_msg->header.stamp.nanosec * 1e-9) : -1.0);
        RCLCPP_INFO(this->get_logger(), "Motion compare delay complete (initial_depth: %.3f, delayed_depth: %.3f)", initial_depth_time_sec_log, delayed_depth_time_sec_log);

        // Motion detection and pose selection based on FP success
        grasp_tracker::MotionDetector motion_detector(
            tf_buffer_, base_frame, camera_frame, ring_,
            [this](const cv::Mat &rgb, const cv::Mat &depth_m, const Eigen::Matrix4f &prev_pose,
                   const std::string &class_id, Eigen::Matrix4f &cur_pose) -> bool {
                if (!foundationpose_initialized_ || !foundationpose_) return false;
                return foundationpose_->Track(rgb, depth_m, prev_pose, class_id, cur_pose);
            },
            this->get_logger());

        bool moving = false;
        geometry_msgs::msg::PoseArray poses;
        // For result bbox: capture FP pose and loader used for sampling to avoid recomputation
        std::optional<Eigen::Matrix4f> fp_bbox_pose_cam;
        std::shared_ptr<detection_6d::BaseMeshLoader> fp_bbox_loader;
        std::optional<builtin_interfaces::msg::Time> fp_bbox_stamp;
        if (fp_register_ok && last_register_pose_.has_value()) {
            // Evaluate motion using FP tracking and reuse last tracked pose from it
            double avg_vx_mps = 0.0; int steps_used = 0;
            Eigen::Matrix4f last_tracked_pose_cam = Eigen::Matrix4f::Identity();
            bool have_last_tracked_pose = false;
            bool belt_moving_fp = motion_detector.evaluate_belt_motion_fp(
                rclcpp::Time(delayed_depth_msg->header.stamp),
                last_register_pose_, last_register_class_id_, last_register_stamp_,
                avg_vx_mps, steps_used, last_tracked_pose_cam, have_last_tracked_pose);
            moving = belt_moving_fp;
            if (belt_moving_fp) {
                RCLCPP_INFO(this->get_logger(), "FP-Track base X motion detected: avg_vx=%.3f m/s over %d steps", avg_vx_mps, steps_used);
            } else if (steps_used > 0) {
                RCLCPP_INFO(this->get_logger(), "FP-Track base X motion stable: avg_vx=%.3f m/s over %d steps", avg_vx_mps, steps_used);
            }
            // Update the last FP track time based on evaluation outcome
            if (have_last_tracked_pose) {
                last_fp_track_stamp_ = delayed_depth_msg->header.stamp;
            }
            if (steps_used < 2) {
                // FP track insufficient; fallback to ROI motion detection
                moving = motion_detector.evaluate_belt_motion_roi(prev_depth_msg, delayed_depth_msg, bbox);
                RCLCPP_INFO(this->get_logger(), "ROI moving after delay (FP insufficient steps): %s", moving ? "true" : "false");
            }

            // Reuse the final tracked pose from belt-motion evaluation to avoid duplicate tracking
            bool computed_from_fp_patch = false;
            if (fp_chosen_loader) {
                Eigen::Matrix4f final_pose_cam = have_last_tracked_pose ? last_tracked_pose_cam : *last_register_pose_;
                auto patch = grasp_tracker::build_patch_from_fp_result(final_pose_cam, fp_chosen_loader, camera_frame, delayed_depth_msg->header.stamp, base_frame, tf_buffer_, false, this->get_logger());
                // Sanity check: if patch center (base frame) is below z_filter_height, fallback to plane segmentation
                bool use_fp_patch = true;
                try {
                    geometry_msgs::msg::TransformStamped tf_F_to_base = tf_buffer_.lookupTransform(base_frame, patch.frame.frame_id, tf2::TimePointZero);
                    Eigen::Isometry3d B_T_F = tf2::transformToEigen(tf_F_to_base.transform);
                    Eigen::Isometry3f B_T_Pc = B_T_F.cast<float>() * patch.F_T_P;
                    float center_z_base = B_T_Pc.translation().z();
                    if (center_z_base < static_cast<float>(z_filter_height)) {
                        RCLCPP_WARN(this->get_logger(), "[sanity] FP patch center below z_filter (%.3f < %.3f). Falling back to plane segmentation.", center_z_base, z_filter_height);
                        use_fp_patch = false;
                    }
                } catch (const std::exception &e) {
                    RCLCPP_WARN(this->get_logger(), "[sanity] Failed to TF patch center for sanity check: %s", e.what());
                }

                if (use_fp_patch) {
                    poses = grasp_tracker::sample_poses_from_patch(patch, base_frame, tf_buffer_, this->get_logger(), z_filter_height, last_register_class_id_);
                    computed_from_fp_patch = true;
                    // Save FP pose and timestamp for bbox (align with visualization at delayed_depth_msg)
                    fp_bbox_pose_cam = final_pose_cam;
                    fp_bbox_loader = fp_chosen_loader;
                    fp_bbox_stamp = delayed_depth_msg->header.stamp;
                }
                // Publish visualization of final tracked FP pose regardless
                grasp_tracker::FpViz viz(fp_marker_pub_, fp_axes_pub_);
                viz.publishFoundationPoseVisualization(final_pose_cam, delayed_depth_msg->header, camera_frame, fp_chosen_loader);
            }

            if (!computed_from_fp_patch) {
                // Fallback: estimate ROI motion and compute plane-based grasps
                moving = motion_detector.evaluate_belt_motion_roi(prev_depth_msg, delayed_depth_msg, bbox);
                RCLCPP_INFO(this->get_logger(), "ROI moving after 0.2s delay: %s", moving ? "true" : "false");
                auto grasp_compute_start_time = std::chrono::high_resolution_clock::now();
                poses = grasp_tracker::compute_grasps(
                    depth_msg, bbox, base_frame, camera_frame, fx_, fy_, cx_, cy_, z_filter_height,
                    this->get_logger(), tf_buffer_, inlier_cloud_pub_, image_pub_, class_id_selected);
                auto grasp_compute_end_time = std::chrono::high_resolution_clock::now();
                auto grasp_compute_duration = std::chrono::duration_cast<std::chrono::microseconds>(grasp_compute_end_time - grasp_compute_start_time);
                RCLCPP_INFO(this->get_logger(), "Grasp computation time: %.3f ms", grasp_compute_duration.count() / 1000.0);
            }

            if (!poses.poses.empty()) {
                geometry_msgs::msg::PoseStamped ps;
                ps.header.frame_id = poses.header.frame_id;
                ps.header.stamp = poses.header.stamp;
                ps.pose = poses.poses.front();
                grasp_pose_pub_->publish(ps);

                // Visualize target Z axis as an arrow
                try {
                    visualization_msgs::msg::Marker arrow;
                    arrow.header = ps.header;
                    arrow.ns = "target_pose";
                    arrow.id = 0;
                    arrow.type = visualization_msgs::msg::Marker::ARROW;
                    arrow.action = visualization_msgs::msg::Marker::ADD;
                    arrow.pose = ps.pose;
                    // Rotate marker so its +X aligns with target pose +Z
                    Eigen::Quaterniond q_pose(ps.pose.orientation.w, ps.pose.orientation.x, ps.pose.orientation.y, ps.pose.orientation.z);
                    Eigen::AngleAxisd rot_y_neg90(-M_PI/2.0, Eigen::Vector3d::UnitY());
                    Eigen::Quaterniond q_vis = q_pose * Eigen::Quaterniond(rot_y_neg90);
                    arrow.pose.orientation.x = q_vis.x();
                    arrow.pose.orientation.y = q_vis.y();
                    arrow.pose.orientation.z = q_vis.z();
                    arrow.pose.orientation.w = q_vis.w();
                    arrow.scale.x = 0.15; // shaft length
                    arrow.scale.y = 0.01;  // shaft diameter
                    arrow.scale.z = 0.02;  // head diameter
                    arrow.color.r = 0.0f; arrow.color.g = 1.0f; arrow.color.b = 1.0f; arrow.color.a = 1.0f;
                    target_z_pub_->publish(arrow);
                } catch (...) {}
            }
        }
        // Populate class_id from selected_detection
        std::string class_id_str;
        if (have_selected_detection && !selected_detection.results.empty()) {
            const auto &results = selected_detection.results;
            auto best_it = std::max_element(results.begin(), results.end(), [](const auto &a, const auto &b){
                return a.hypothesis.score < b.hypothesis.score;
            });
            class_id_str = best_it->hypothesis.class_id;
        }
        result->class_id = class_id_str;

        if (poses.poses.size() == 0) {
            RCLCPP_WARN(this->get_logger(), "No valid grasp poses");
            goal_handle->abort(result);
            return;
        }
        
        // Populate bbox/patch in result: prefer FP 3D bbox used for sampling; else thin plane-based bbox
        {
            geometry_msgs::msg::Pose bbox_pose_msg;
            geometry_msgs::msg::Vector3 bbox_dims_msg;
            bool filled_bbox = false;

            // Case A: use FP pose used for sampling to align with visualization
            if (fp_bbox_pose_cam.has_value() && fp_bbox_loader) {
                try {
                    // Lookup base_T_camera at the same stamp used for visualization/sampling
                    rclcpp::Time ref_stamp = fp_bbox_stamp.has_value() ? rclcpp::Time(fp_bbox_stamp.value()) : this->now();
                    geometry_msgs::msg::TransformStamped tf_bc = tf_buffer_.lookupTransform(base_frame, camera_frame, ref_stamp, tf2::durationFromSec(0.2));
                    Eigen::Isometry3f B_T_Cf = tf2::transformToEigen(tf_bc.transform).cast<float>();
                    Eigen::Isometry3f C_T_Obj = Eigen::Isometry3f::Identity();
                    C_T_Obj.matrix() = fp_bbox_pose_cam.value();
                    Eigen::Isometry3f B_T_Obj = B_T_Cf * C_T_Obj;
                    // Fill pose
                    bbox_pose_msg.position.x = B_T_Obj.translation().x();
                    bbox_pose_msg.position.y = B_T_Obj.translation().y();
                    bbox_pose_msg.position.z = B_T_Obj.translation().z();
                    Eigen::Quaternionf q(B_T_Obj.linear());
                    bbox_pose_msg.orientation.x = q.x();
                    bbox_pose_msg.orientation.y = q.y();
                    bbox_pose_msg.orientation.z = q.z();
                    bbox_pose_msg.orientation.w = q.w();
                    // Fill dimensions from mesh loader (AABB in object axes)
                    Eigen::Vector3f dims = fp_bbox_loader->GetObjectDimension();
                    bbox_dims_msg.x = static_cast<double>(dims.x());
                    bbox_dims_msg.y = static_cast<double>(dims.y());
                    bbox_dims_msg.z = static_cast<double>(dims.z());
                    filled_bbox = true;
                } catch (const std::exception &e) {
                    RCLCPP_WARN(this->get_logger(), "[get_grasp_candidates] FP bbox assembly failed: %s", e.what());
                }
            }

            // Case B: fallback to plane patch as a thin bbox
            if (!filled_bbox) {
                try {
                    auto patch = grasp_tracker::segment_plane_patch(
                        depth_msg,
                        bbox,
                        camera_frame,
                        base_frame,
                        tf_buffer_,
                        fx_, fy_, cx_, cy_,
                        z_filter_height,
                        this->get_logger(),
                        inlier_cloud_pub_);
                    // Transform patch pose into base frame
                    geometry_msgs::msg::TransformStamped tf_F_to_base = tf_buffer_.lookupTransform(base_frame, patch.frame.frame_id, tf2::TimePointZero);
                    Eigen::Isometry3f B_T_F = tf2::transformToEigen(tf_F_to_base.transform).cast<float>();
                    Eigen::Isometry3f B_T_P = B_T_F * patch.F_T_P;
                    bbox_pose_msg.position.x = B_T_P.translation().x();
                    bbox_pose_msg.position.y = B_T_P.translation().y();
                    bbox_pose_msg.position.z = B_T_P.translation().z();
                    Eigen::Quaternionf q(B_T_P.linear());
                    bbox_pose_msg.orientation.x = q.x();
                    bbox_pose_msg.orientation.y = q.y();
                    bbox_pose_msg.orientation.z = q.z();
                    bbox_pose_msg.orientation.w = q.w();
                    // Thin bbox dimensions from patch bounds (u,v) and small thickness
                    Eigen::Vector2f sz = patch.rect_uv.sizes();
                    bbox_dims_msg.x = static_cast<double>(sz.x());
                    bbox_dims_msg.y = static_cast<double>(sz.y());
                    bbox_dims_msg.z = 0.005; // thin along local +Z
                } catch (const std::exception &e) {
                    RCLCPP_WARN(this->get_logger(), "[get_grasp_candidates] Plane bbox assembly failed: %s", e.what());
                }
            }

            result->bbox_pose = bbox_pose_msg;
            result->bbox_dimensions = bbox_dims_msg;
        }

        result->poses = poses;
        result->moving = moving;
        pose_pub_->publish(poses);
        {
            std::lock_guard<std::mutex> lock(data_mutex_);
            last_moving_ = moving;
            last_poses_ = poses;
        }
        
        // End total profiling
        auto total_end_time = std::chrono::high_resolution_clock::now();
        auto total_duration = std::chrono::duration_cast<std::chrono::microseconds>(total_end_time - total_start_time);
        RCLCPP_INFO(this->get_logger(), "Total action execution time: %.3f ms", total_duration.count() / 1000.0);

        goal_handle->succeed(result);
    }

    

    // Action servers
    rclcpp_action::Server<GetGraspCandidates>::SharedPtr get_grasp_candidates_server_;
    rclcpp_action::Server<TrackGrasp>::SharedPtr track_grasp_server_;
    
    // Camera info subscriber
    rclcpp::Subscription<sensor_msgs::msg::CameraInfo>::SharedPtr caminfo_sub_;
    
    // Synchronizer
    message_filters::Subscriber<vision_msgs::msg::Detection2DArray> detection_sub_;
    message_filters::Subscriber<sensor_msgs::msg::Image> depth_sub_;
    message_filters::Subscriber<sensor_msgs::msg::Image> color_sub_;
    std::shared_ptr<message_filters::Synchronizer<SyncPolicy>> sync_;
    
    // Publishers
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub_;
    rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub_;
    rclcpp::Publisher<geometry_msgs::msg::PoseArray>::SharedPtr pose_pub_;
    rclcpp::Publisher<geometry_msgs::msg::PoseStamped>::SharedPtr grasp_pose_pub_;
    rclcpp::Publisher<visualization_msgs::msg::Marker>::SharedPtr fp_marker_pub_;
    rclcpp::Publisher<visualization_msgs::msg::MarkerArray>::SharedPtr fp_axes_pub_;
    rclcpp::Publisher<visualization_msgs::msg::Marker>::SharedPtr target_z_pub_;
    rclcpp::Subscription<std_msgs::msg::Bool>::SharedPtr attached_sub_;

    // TF
    tf2_ros::Buffer tf_buffer_;
    tf2_ros::TransformListener tf_listener_;

    // Parameters
    std::string camera_name;
    std::string base_frame;
    std::string camera_frame;
    double z_filter_height;
    double fx_{0.0}, fy_{0.0}, cx_{0.0}, cy_{0.0};

    // Stored synchronized data
    std::vector<vision_msgs::msg::Detection2D> latest_detections_;
    sensor_msgs::msg::Image::ConstSharedPtr latest_depth_image_;
    sensor_msgs::msg::Image::ConstSharedPtr latest_color_image_;
    builtin_interfaces::msg::Time latest_detection_timestamp_;
    sensor_msgs::msg::Image::ConstSharedPtr previous_depth_image_;
    std::vector<vision_msgs::msg::BoundingBox2D> latest_bboxes_;
    std::optional<geometry_msgs::msg::PoseArray> last_poses_;
    std::optional<bool> last_moving_;
    std::mutex data_mutex_;
    std::atomic_bool attached_{false};
    std::atomic<uint64_t> get_candidates_generation_{0};
    double last_filter_time_sec_{0.0};
    std::atomic<double> last_attached_time_sec_{0.0};
    // Timestamp of the last FP tracking processed in get_grasp_candidates (to avoid reusing frames)
    std::optional<rclcpp::Time> last_fp_track_stamp_;
    
    // Action goal timestamp for waiting for fresh data
    std::optional<builtin_interfaces::msg::Time> goal_timestamp_;
    std::condition_variable data_cv_;

    // FoundationPose interface
    std::unique_ptr<::grasp_tracker::FoundationPoseInterface> foundationpose_;
    bool foundationpose_initialized_{false};
};

std::shared_ptr<rclcpp::Node> make_grasp_tracker_node()
{
    return std::make_shared<GraspTrackerNode>();
}
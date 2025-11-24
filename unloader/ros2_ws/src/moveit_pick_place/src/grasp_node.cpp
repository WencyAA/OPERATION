#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <vision_msgs/msg/detection2_d_array.hpp>
#include <geometry_msgs/msg/pose_array.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <cv_bridge/cv_bridge.h>
#include <message_filters/subscriber.h>
#include <message_filters/sync_policies/approximate_time.h>
#include <message_filters/synchronizer.h>

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/sample_consensus/method_types.h>
#include <pcl/sample_consensus/model_types.h>
#include <pcl/segmentation/sac_segmentation.h>
#include <pcl/filters/extract_indices.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/common/eigen.h>
#include <pcl_conversions/pcl_conversions.h>

#include <tf2_ros/transform_listener.h>
#include <tf2_ros/buffer.h>
#include <tf2_eigen/tf2_eigen.hpp>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>

#include <opencv2/opencv.hpp>
#include <Eigen/Dense>

#include <rclcpp_action/rclcpp_action.hpp>

#include <moveit_pick_place/action/generate_grasps.hpp>

class SuctionGraspFromDepth : public rclcpp::Node
{
public:
    using GenerateGrasps = moveit_pick_place::action::GenerateGrasps;
    using GoalHandleGenerateGrasps = rclcpp_action::ServerGoalHandle<GenerateGrasps>;

    SuctionGraspFromDepth() : Node("suction_grasp_from_depth"), tf_buffer_(this->get_clock()), tf_listener_(tf_buffer_)
    {
        this->declare_parameter("voxel_size", 0.005);
        this->declare_parameter("arm_base_height", 1.01);
        // this->declare_parameter("min_height", 0.78);
        this->declare_parameter("min_height", 0.93);
        this->declare_parameter("base_frame", "link_base");
        this->declare_parameter("camera_name", "camera");
        this->declare_parameter("camera_frame", "_color_optical_frame");

        base_frame = this->get_parameter("base_frame").as_string();
        camera_name = this->get_parameter("camera_name").as_string();
        camera_frame = camera_name + this->get_parameter("camera_frame").as_string();

        z_filter_height = this->get_parameter("min_height").as_double() - this->get_parameter("arm_base_height").as_double();

        while (rclcpp::ok() && (!tf_buffer_._frameExists(camera_frame) || !tf_buffer_.canTransform(base_frame, camera_frame, tf2::TimePointZero, tf2::durationFromSec(1.0)))) {
            RCLCPP_WARN(this->get_logger(), "Waiting for transform");
            rclcpp::sleep_for(std::chrono::milliseconds(500));
        }

        caminfo_sub_ = this->create_subscription<sensor_msgs::msg::CameraInfo>(
            "/camera/" + camera_name + "/aligned_depth_to_color/camera_info", 10,
            [this](sensor_msgs::msg::CameraInfo::SharedPtr msg) {
                fx_ = msg->k[0]; fy_ = msg->k[4]; cx_ = msg->k[2]; cy_ = msg->k[5];
            });

        detection_sub_ = this->create_subscription<vision_msgs::msg::Detection2DArray>(
            "/detections", 10,
            [this](vision_msgs::msg::Detection2DArray::SharedPtr msg) {
                if (msg->detections.empty()) latest_bbox_.reset();
                else latest_bbox_ = *std::max_element(
                    msg->detections.begin(), msg->detections.end(),
                    [](const auto &a, const auto &b) {
                        // return a.bbox.size_x * a.bbox.size_y < b.bbox.size_x * b.bbox.size_y;
                        return a.bbox.center.position.x < b.bbox.center.position.x;
                    });
            });

        depth_sub_ = this->create_subscription<sensor_msgs::msg::Image>(
            "/camera/" + camera_name + "/aligned_depth_to_color/image_raw", 10,
            [this](sensor_msgs::msg::Image::SharedPtr msg) {
                std::lock_guard<std::mutex> lock(depth_mutex_);
                latest_depth_image_ = msg;
            });

        image_pub_ = this->create_publisher<sensor_msgs::msg::Image>("/suction_candidates_image", 10);
        inlier_cloud_pub_ = this->create_publisher<sensor_msgs::msg::PointCloud2>("/inlier_plane", 10);
        pose_pub_ = this->create_publisher<geometry_msgs::msg::PoseArray>("/suction_poses", 10);

        action_server_ = rclcpp_action::create_server<GenerateGrasps>(
            this,
            "generate_grasps",
            std::bind(&SuctionGraspFromDepth::handle_goal, this, std::placeholders::_1, std::placeholders::_2),
            std::bind(&SuctionGraspFromDepth::handle_cancel, this, std::placeholders::_1),
            std::bind(&SuctionGraspFromDepth::handle_accepted, this, std::placeholders::_1)
        );

        RCLCPP_INFO(this->get_logger(), "Action server ready.");
    }

private:
    rclcpp_action::GoalResponse handle_goal(const rclcpp_action::GoalUUID &, std::shared_ptr<const GenerateGrasps::Goal>) {
        return rclcpp_action::GoalResponse::ACCEPT_AND_EXECUTE;
    }

    rclcpp_action::CancelResponse handle_cancel(const std::shared_ptr<GoalHandleGenerateGrasps>) {
        return rclcpp_action::CancelResponse::ACCEPT;
    }

    void handle_accepted(const std::shared_ptr<GoalHandleGenerateGrasps> goal_handle) {
        std::thread{std::bind(&SuctionGraspFromDepth::execute, this, goal_handle)}.detach();
    }

    void execute(const std::shared_ptr<GoalHandleGenerateGrasps> goal_handle) {
        auto goal = goal_handle->get_goal();
        auto bbox = goal->bbox;

        auto result = std::make_shared<GenerateGrasps::Result>();

        sensor_msgs::msg::Image::SharedPtr depth_msg;
        {
            std::lock_guard<std::mutex> lock(depth_mutex_);
            depth_msg = latest_depth_image_;
        }

        if (!depth_msg) {
            RCLCPP_WARN(this->get_logger(), "No depth image received yet");
            goal_handle->abort(result);
            return;
        }

        auto poses = compute_grasps(depth_msg, bbox);
        if (poses.poses.size() == 0) {
            RCLCPP_WARN(this->get_logger(), "No valid grasp poses");
            goal_handle->abort(result);
            return;
        }
        result->poses = poses;
        pose_pub_->publish(poses);
        goal_handle->succeed(result);
    }

    bool wait_for_depth_image(sensor_msgs::msg::Image::SharedPtr &msg_out) {
        auto sub = this->create_subscription<sensor_msgs::msg::Image>(
            "/camera/" + camera_name + "/aligned_depth_to_color/image_raw", 1,
            [&msg_out](sensor_msgs::msg::Image::SharedPtr msg) {
                msg_out = msg;
            });
        rclcpp::sleep_for(std::chrono::milliseconds(500));
        return msg_out != nullptr;
    }

    geometry_msgs::msg::PoseArray compute_grasps(sensor_msgs::msg::Image::SharedPtr msg, vision_msgs::msg::BoundingBox2D bbox)
    {
        geometry_msgs::msg::PoseArray poses;
        poses.header.frame_id = base_frame;
        poses.header.stamp = msg->header.stamp;

        // if (!latest_bbox_.has_value()) return poses;

        float voxel_size = this->get_parameter("voxel_size").as_double();

        geometry_msgs::msg::TransformStamped tf_cam_to_base;
        try {
            tf_cam_to_base = tf_buffer_.lookupTransform(base_frame, camera_frame, tf2::TimePointZero);
        } catch (tf2::TransformException &ex) {
            RCLCPP_WARN(this->get_logger(), "TF lookup failed: %s", ex.what());
            return poses;
        }

        Eigen::Affine3d T_cam_to_base = tf2::transformToEigen(tf_cam_to_base.transform);
        cv_bridge::CvImagePtr cv_ptr = cv_bridge::toCvCopy(msg, msg->encoding);
        cv::Mat depth_img = cv_ptr->image;
        cv::Mat vis_img;
        cv::normalize(depth_img, vis_img, 0, 255, cv::NORM_MINMAX);
        vis_img.convertTo(vis_img, CV_8U);
        cv::cvtColor(vis_img, vis_img, cv::COLOR_GRAY2BGR);

        // const auto &bbox = latest_bbox_.value().bbox;
        int umin = std::max(0, static_cast<int>(bbox.center.position.x - bbox.size_x / 2));
        int umax = std::min(depth_img.cols, static_cast<int>(bbox.center.position.x + bbox.size_x / 2));
        int vmin = std::max(0, static_cast<int>(bbox.center.position.y - bbox.size_y / 2));
        int vmax = std::min(depth_img.rows, static_cast<int>(bbox.center.position.y + bbox.size_y / 2));

        pcl::PointCloud<pcl::PointXYZ>::Ptr cloud(new pcl::PointCloud<pcl::PointXYZ>());
        for (int v = vmin; v < vmax; ++v) {
            for (int u = umin; u < umax; ++u) {
                float z = depth_img.at<uint16_t>(v, u) / 1000.0f;
                if ((z > 0.01f) && (z < 2.0f)) {
                    float x = (u - cx_) * z / fx_;
                    float y = (v - cy_) * z / fy_;
                    Eigen::Vector4f pt_cam(x, y, z, 1.0f);
                    Eigen::Vector4f pt_base = T_cam_to_base.matrix().cast<float>() * pt_cam;
                    // RCLCPP_INFO(this->get_logger(), "%.3f", pt_base.z());
                    if ((pt_base.z() < z_filter_height) || (pt_base.z() > 0.3)) continue;
                    cloud->points.emplace_back(x, y, z);
                }
            }
        }

        if (cloud->empty()) {
            RCLCPP_WARN(this->get_logger(), "No valid depth points for plane fitting");
            return poses;
        }

        pcl::VoxelGrid<pcl::PointXYZ> voxel;
        voxel.setInputCloud(cloud);
        voxel.setLeafSize(voxel_size, voxel_size, voxel_size);
        pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_ds(new pcl::PointCloud<pcl::PointXYZ>());
        voxel.filter(*cloud_ds);

        pcl::ModelCoefficients::Ptr coefficients(new pcl::ModelCoefficients);
        pcl::PointIndices::Ptr inliers(new pcl::PointIndices);
        pcl::SACSegmentation<pcl::PointXYZ> seg;
        seg.setOptimizeCoefficients(true);
        seg.setModelType(pcl::SACMODEL_PLANE);
        seg.setMethodType(pcl::SAC_RANSAC);
        seg.setDistanceThreshold(0.005);
        seg.setInputCloud(cloud_ds);
        seg.segment(*inliers, *coefficients);

        if (inliers->indices.size() < 30) {
            RCLCPP_WARN(this->get_logger(), "Too few inliers from RANSAC (%lu)", inliers->indices.size());
            return poses;
        }

        pcl::PointCloud<pcl::PointXYZ>::Ptr plane(new pcl::PointCloud<pcl::PointXYZ>());
        pcl::ExtractIndices<pcl::PointXYZ> extract;
        extract.setInputCloud(cloud_ds);
        extract.setIndices(inliers);
        extract.filter(*plane);

        sensor_msgs::msg::PointCloud2 out_msg;
        pcl::toROSMsg(*plane, out_msg);
        out_msg.header = msg->header;
        inlier_cloud_pub_->publish(out_msg);

        Eigen::MatrixXf mat(3, plane->size());
        for (size_t i = 0; i < plane->size(); ++i)
            mat.col(i) = Eigen::Vector3f(plane->points[i].x, plane->points[i].y, plane->points[i].z);

        Eigen::Vector3f center = mat.rowwise().mean();
        mat.colwise() -= center;

        Eigen::Matrix3f cov = mat * mat.transpose() / mat.cols();
        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3f> eig(cov);
        Eigen::Vector3f normal = eig.eigenvectors().col(0);

        Eigen::Vector3f z_axis = -normal;
        Eigen::Vector3f z_base = T_cam_to_base.linear().cast<float>() * z_axis;
        if (z_base.z() > 0) {
            z_axis = -z_axis;
        }

        for (int i = 0; i < 8; ++i) {
            float angle = i * M_PI / 4.0f;
            Eigen::AngleAxisf rot_about_z(angle, z_axis);
            Eigen::Vector3f base_x(1.0f, 0.0f, 0.0f);
            Eigen::Vector3f x_axis = rot_about_z * (base_x - base_x.dot(z_axis) * z_axis).normalized();
            Eigen::Vector3f y_axis = z_axis.cross(x_axis);

            Eigen::Matrix3f rot;
            rot.col(0) = x_axis;
            rot.col(1) = y_axis;
            rot.col(2) = z_axis;
            Eigen::Quaternionf q(rot);

            geometry_msgs::msg::Pose pose;
            pose.position.x = center.x();
            pose.position.y = center.y();
            pose.position.z = center.z();
            pose.orientation.x = q.x();
            pose.orientation.y = q.y();
            pose.orientation.z = q.z();
            pose.orientation.w = q.w();

            geometry_msgs::msg::PoseStamped pose_cam, pose_base;
            pose_cam.pose = pose;
            pose_cam.header.frame_id = camera_frame;
            pose_cam.header.stamp = msg->header.stamp;

            try {
                tf2::doTransform(pose_cam, pose_base, tf_cam_to_base);
                poses.poses.push_back(pose_base.pose);
            } catch (tf2::TransformException &ex) {
                RCLCPP_WARN(this->get_logger(), "Pose transform failed: %s", ex.what());
            }
        }

        int u = static_cast<int>((center.x() * fx_ / center.z()) + cx_);
        int v = static_cast<int>((center.y() * fy_ / center.z()) + cy_);
        if (u >= 0 && u < vis_img.cols && v >= 0 && v < vis_img.rows)
            cv::circle(vis_img, cv::Point(u, v), 4, cv::Scalar(0, 255, 0), -1);

        cv_bridge::CvImage vis;
        vis.header = msg->header;
        vis.encoding = "bgr8";
        vis.image = vis_img;
        image_pub_->publish(*vis.toImageMsg());

        return poses;
    }

    rclcpp_action::Server<GenerateGrasps>::SharedPtr action_server_;
    rclcpp::Subscription<sensor_msgs::msg::CameraInfo>::SharedPtr caminfo_sub_;
    rclcpp::Subscription<vision_msgs::msg::Detection2DArray>::SharedPtr detection_sub_;
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr depth_sub_;
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub_;
    rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub_;
    rclcpp::Publisher<geometry_msgs::msg::PoseArray>::SharedPtr pose_pub_;

    tf2_ros::Buffer tf_buffer_;
    tf2_ros::TransformListener tf_listener_;

    std::string camera_name;
    std::string base_frame;
    std::string camera_frame;

    double z_filter_height;
    double fx_{0.0}, fy_{0.0}, cx_{0.0}, cy_{0.0};
    std::optional<vision_msgs::msg::Detection2D> latest_bbox_;
    sensor_msgs::msg::Image::SharedPtr latest_depth_image_;
    std::mutex depth_mutex_;
};

int main(int argc, char **argv)
{
    rclcpp::init(argc, argv);
    rclcpp::spin(std::make_shared<SuctionGraspFromDepth>());
    rclcpp::shutdown();
    return 0;
}
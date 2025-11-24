#include <grasp_tracker/candidates.hpp>

#include <rclcpp/rclcpp.hpp>
#include <tf2_geometry_msgs/tf2_geometry_msgs.hpp>
#include <tf2_eigen/tf2_eigen.hpp>

#include <cv_bridge/cv_bridge.h>
#include <opencv2/opencv.hpp>

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/segmentation/sac_segmentation.h>
#include <pcl/filters/extract_indices.h>
#include <pcl_conversions/pcl_conversions.h>

#include <Eigen/Dense>
#include <detection_6d_foundationpose/mesh_loader.hpp>
#include <grasp_tracker/depth_ops.hpp>
#include <grasp_tracker/fp_interface.hpp>

namespace grasp_tracker
{

// compute_candidates_from_fp deprecated; inlined in node executor

SurfacePatch build_patch_from_fp_bbox(const Eigen::Isometry3f &C_T_BB,
                                      const Eigen::Vector3f &bbox_dims,
                                      const std::string &camera_frame,
                                      const rclcpp::Time &stamp,
                                      const std::string &base_frame,
                                      tf2_ros::Buffer &tf_buffer,
                                      bool force_negative_object_z_face,
                                      rclcpp::Logger logger)
{
    SurfacePatch patch;
    patch.frame.frame_id = camera_frame;
    patch.frame.stamp = stamp;

    // Axis-align patch with the bbox (no alignment to base frame here)
    // Use bbox's own axes directly; alignment to base will be handled in sampling
    Eigen::Vector3f x_axis = C_T_BB.linear().col(0);
    Eigen::Vector3f y_axis = C_T_BB.linear().col(1);
    Eigen::Vector3f z_axis = C_T_BB.linear().col(2);

    patch.F_T_P = Eigen::Isometry3f::Identity();
    patch.F_T_P.linear().col(0) = x_axis;
    patch.F_T_P.linear().col(1) = y_axis;
    patch.F_T_P.linear().col(2) = z_axis;

    // Place the patch at the chosen approachable face center
    // Option A: force the -Z face in object frame (for servoing)
    // Option B: original logic: choose face by base-frame Z of object +Z
    if (force_negative_object_z_face) {
        patch.F_T_P.translation() = C_T_BB.translation() - 0.5f * bbox_dims.z() * z_axis;
    } else {
        try {
            auto tf_cb = tf_buffer.lookupTransform(camera_frame, base_frame, tf2::TimePointZero);
            Eigen::Matrix3f R_cb = tf2::transformToEigen(tf_cb.transform).linear().cast<float>();
            Eigen::Vector3f z_base = R_cb.transpose() * z_axis;
            if (z_base.z() > 0.0f) {
                patch.F_T_P.translation() = C_T_BB.translation() + 0.5f * bbox_dims.z() * z_axis;
            } else {
                patch.F_T_P.translation() = C_T_BB.translation() - 0.5f * bbox_dims.z() * z_axis;
            }
        } catch (...) {
            // Fallback to front face along -Z if TF is unavailable
            patch.F_T_P.translation() = C_T_BB.translation() - 0.5f * bbox_dims.z() * z_axis;
        }
    }

    // Bounds: use bbox projected onto plane as a rectangle centered at origin
    float half_u = 0.5f * bbox_dims.x();
    float half_v = 0.5f * bbox_dims.y();
    patch.bounds_type = BoundsType::Rect;
    patch.rect_uv = Eigen::AlignedBox2f(Eigen::Vector2f(-half_u, -half_v), Eigen::Vector2f(half_u, half_v));
    patch.confidence = 1.0f;
    return patch;
}

SurfacePatch build_patch_from_fp_result(const Eigen::Matrix4f &C_T_Mesh_m4,
                                        const std::shared_ptr<detection_6d::BaseMeshLoader> &loader,
                                        const std::string &camera_frame,
                                        const rclcpp::Time &stamp,
                                        const std::string &base_frame,
                                        tf2_ros::Buffer &tf_buffer,
                                        bool force_negative_object_z_face,
                                        rclcpp::Logger logger)
{
    // Convert FP mesh pose (4x4) to isometry
    Eigen::Isometry3f C_T_Mesh = Eigen::Isometry3f::Identity();
    C_T_Mesh.matrix() = C_T_Mesh_m4;
    // Use axis-aligned dimensions (AABB) stored in the loader by default
    Eigen::Vector3f dims = loader ? loader->GetObjectDimension() : Eigen::Vector3f(0.1f, 0.1f, 0.1f);
    // Build patch from bbox using the mesh pose directly (bbox assumed aligned with mesh)
    return build_patch_from_fp_bbox(C_T_Mesh, dims, camera_frame, stamp, base_frame, tf_buffer, force_negative_object_z_face, logger);
}

SurfacePatch segment_plane_patch(const sensor_msgs::msg::Image::ConstSharedPtr &msg,
                                 const vision_msgs::msg::BoundingBox2D &bbox,
                                 const std::string &camera_frame,
                                 const std::string &base_frame,
                                 tf2_ros::Buffer &tf_buffer,
                                 double fx, double fy, double cx, double cy,
                                 double z_filter_height,
                                 rclcpp::Logger logger,
                                 rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub)
{
    SurfacePatch patch;
    patch.frame.frame_id = camera_frame;
    patch.frame.stamp = msg->header.stamp;

    cv_bridge::CvImagePtr cv_ptr = cv_bridge::toCvCopy(msg, msg->encoding);
    cv::Mat depth_img = cv_ptr->image;

    // Lookup T_cam_to_base to compute base-frame Z fast during ROI filtering
    Eigen::Matrix3d R_cam_to_base;
    Eigen::Vector3d origin_base;
    try {
        geometry_msgs::msg::TransformStamped tf_cam_to_base = tf_buffer.lookupTransform(base_frame, camera_frame, tf2::TimePointZero);
        Eigen::Affine3d T_cam_to_base = tf2::transformToEigen(tf_cam_to_base.transform);
        R_cam_to_base = T_cam_to_base.linear();
        origin_base = T_cam_to_base.translation();
    } catch (const tf2::TransformException &ex) {
        RCLCPP_WARN(logger, "[segment_plane_patch] TF lookup failed: %s", ex.what());
        return patch;
    }

    int umin = std::max(0, static_cast<int>(bbox.center.position.x - bbox.size_x / 2));
    int umax = std::min(depth_img.cols, static_cast<int>(bbox.center.position.x + bbox.size_x / 2));
    int vmin = std::max(0, static_cast<int>(bbox.center.position.y - bbox.size_y / 2));
    int vmax = std::min(depth_img.rows, static_cast<int>(bbox.center.position.y + bbox.size_y / 2));

    int roi_width = std::max(0, umax - umin);
    int roi_height = std::max(0, vmax - vmin);
    int roi_area = roi_width * roi_height;
    const int target_max_samples = 20000;
    int stride = 1;
    if (roi_area > target_max_samples) {
        stride = static_cast<int>(std::sqrt(static_cast<double>(roi_area) / static_cast<double>(target_max_samples)));
        if (stride < 1) stride = 1;
    }

    pcl::PointCloud<pcl::PointXYZ>::Ptr cloud(new pcl::PointCloud<pcl::PointXYZ>());
    for (int v = vmin; v < vmax; v += stride) {
        const uint16_t* row_ptr = depth_img.ptr<uint16_t>(v);
        for (int u = umin; u < umax; u += stride) {
            uint16_t dmm = row_ptr[u];
            if (dmm == 0) continue;
            float z = static_cast<float>(dmm) * 0.001f;
            if (z <= 0.01f || z >= 2.0f) continue;
            float x = (static_cast<float>(u) - static_cast<float>(cx)) * z / static_cast<float>(fx);
            float y = (static_cast<float>(v) - static_cast<float>(cy)) * z / static_cast<float>(fy);
            // Compute base-frame Z using a cheap dot product instead of full 4x4 multiply
            double base_z = R_cam_to_base(2,0) * static_cast<double>(x)
                            + R_cam_to_base(2,1) * static_cast<double>(y)
                            + R_cam_to_base(2,2) * static_cast<double>(z)
                            + origin_base.z();
            if ((base_z < z_filter_height) || (base_z > 0.3)) continue;
            cloud->points.emplace_back(x, y, z);
        }
    }

    if (cloud->empty()) {
        RCLCPP_WARN(logger, "[segment_plane_patch] No valid depth points for plane fitting");
        return patch;
    }

    pcl::VoxelGrid<pcl::PointXYZ> voxel;
    voxel.setInputCloud(cloud);
    float voxel_size = 0.005f;
    voxel.setLeafSize(voxel_size, voxel_size, voxel_size);
    pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_ds(new pcl::PointCloud<pcl::PointXYZ>());
    voxel.filter(*cloud_ds);

    pcl::ModelCoefficients::Ptr coefficients(new pcl::ModelCoefficients);
    pcl::PointIndices::Ptr inliers(new pcl::PointIndices);
    pcl::SACSegmentation<pcl::PointXYZ> seg;
    seg.setOptimizeCoefficients(true);
    seg.setModelType(pcl::SACMODEL_PLANE);
    seg.setMethodType(pcl::SAC_RANSAC);
    seg.setDistanceThreshold(0.01);
    seg.setInputCloud(cloud_ds);
    seg.segment(*inliers, *coefficients);

    if (inliers->indices.size() < 30) {
        RCLCPP_WARN(logger, "[segment_plane_patch] Too few inliers from RANSAC (%lu)", inliers->indices.size());
        return patch;
    }

    pcl::PointCloud<pcl::PointXYZ>::Ptr plane(new pcl::PointCloud<pcl::PointXYZ>());
    pcl::ExtractIndices<pcl::PointXYZ> extract;
    extract.setInputCloud(cloud_ds);
    extract.setIndices(inliers);
    extract.filter(*plane);

    if (inlier_cloud_pub) {
        sensor_msgs::msg::PointCloud2 out_msg;
        pcl::toROSMsg(*plane, out_msg);
        out_msg.header = msg->header;
        inlier_cloud_pub->publish(out_msg);
    }

    Eigen::MatrixXf mat(3, plane->size());
    for (size_t i = 0; i < plane->size(); ++i)
        mat.col(i) = Eigen::Vector3f(plane->points[i].x, plane->points[i].y, plane->points[i].z);
    Eigen::Vector3f centroid = mat.rowwise().mean();
    Eigen::MatrixXf mat_centered = mat.colwise() - centroid;
    Eigen::Matrix3f cov = mat_centered * mat_centered.transpose() / mat_centered.cols();
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3f> eig(cov);
    Eigen::Vector3f normal = eig.eigenvectors().col(0);

    // Set z-axis from plane normal (no base-frame flipping here)
    Eigen::Vector3f z_axis = -normal; // suction approach dir (camera convention)
    // Seed x-axis from camera X projected into the plane; alignment to base is handled in sampling
    Eigen::Vector3f cam_x = Eigen::Vector3f::UnitX();
    Eigen::Vector3f x_axis = cam_x - cam_x.dot(z_axis) * z_axis;
    if (x_axis.norm() < 1e-6f) {
        cam_x = Eigen::Vector3f::UnitY();
        x_axis = cam_x - cam_x.dot(z_axis) * z_axis;
    }
    x_axis.normalize();
    Eigen::Vector3f y_axis = z_axis.cross(x_axis).normalized();

    Eigen::Isometry3f C_T_P = Eigen::Isometry3f::Identity();
    C_T_P.linear().col(0) = x_axis;
    C_T_P.linear().col(1) = y_axis;
    C_T_P.linear().col(2) = z_axis;
    C_T_P.translation() = centroid;

    patch.F_T_P = C_T_P; // camera is the native frame
    patch.bounds_type = BoundsType::Rect;

    float min_u = std::numeric_limits<float>::max(), max_u = -std::numeric_limits<float>::max();
    float min_v = std::numeric_limits<float>::max(), max_v = -std::numeric_limits<float>::max();
    Eigen::Isometry3f P_T_C = C_T_P.inverse();
    for (const auto &pt : plane->points) {
        Eigen::Vector3f p_cam(pt.x, pt.y, pt.z);
        Eigen::Vector3f p_P = P_T_C * p_cam;
        float u = p_P.x();
        float v = p_P.y();
        if (u < min_u) min_u = u; if (u > max_u) max_u = u;
        if (v < min_v) min_v = v; if (v > max_v) max_v = v;
    }
    patch.rect_uv = Eigen::AlignedBox2f(Eigen::Vector2f(min_u, min_v), Eigen::Vector2f(max_u, max_v));
    return patch;
}

geometry_msgs::msg::PoseArray sample_poses_from_patch(const SurfacePatch &patch_P,
                                                      const std::string &base_frame,
                                                      tf2_ros::Buffer &tf_buffer,
                                                      rclcpp::Logger logger,
                                                      double z_filter_height,
                                                      const std::string &class_id)
{
    geometry_msgs::msg::PoseArray poses;
    poses.header.frame_id = base_frame;
    poses.header.stamp = patch_P.frame.stamp;

    geometry_msgs::msg::TransformStamped tf_F_to_base;
    try {
        tf_F_to_base = tf_buffer.lookupTransform(base_frame, patch_P.frame.frame_id, tf2::TimePointZero);
    } catch (tf2::TransformException &ex) {
        RCLCPP_WARN(logger, "[sample_poses_from_patch] TF lookup failed: %s", ex.what());
        return poses;
    }
    Eigen::Isometry3d B_T_F = tf2::transformToEigen(tf_F_to_base.transform);
    Eigen::Isometry3f B_T_P = B_T_F.cast<float>() * patch_P.F_T_P;

    // Apply upslope adjustment in patch space using base-frame +Z (skip for bowls)
    // Conditions to adjust:
    // - center_z_base <= z_filter_height + 0.03
    // - patch-to-ground plane angle >= 30 degrees (i.e., sufficiently tilted)
    // If conditions pass:
    // - Project base-frame +Z onto the plane to get upslope direction in patch
    // - Move center along upslope, capped by top edge minus 0.04 m
    {
        Eigen::Vector3f p_center_base = B_T_P.translation();
        RCLCPP_DEBUG(logger, "[sample_poses_from_patch] center_base_z=%.3f, threshold=%.3f", static_cast<double>(p_center_base.z()), z_filter_height + 0.02);

        // Compute plane-to-ground angle using normals (ignore normal sign)
        const float angle_thresh_deg = 30.0f;
        Eigen::Vector3f n_patch = B_T_P.linear().col(2);
        float n_norm = n_patch.norm();
        if (n_norm > 1e-6f) n_patch /= n_norm; else n_patch = Eigen::Vector3f::UnitZ();
        Eigen::Vector3f n_ground = Eigen::Vector3f::UnitZ();
        float cos_ang = std::fabs(n_patch.dot(n_ground));
        cos_ang = std::min(1.0f, std::max(0.0f, cos_ang));
        float angle_deg = std::acos(cos_ang) * 57.2957795f; // rad to deg
        RCLCPP_DEBUG(logger, "[sample_poses_from_patch] plane angle to ground=%.2f deg (thresh=%.1f)", angle_deg, angle_thresh_deg);

        bool allow_adjust = (angle_deg >= angle_thresh_deg);
        if (class_id != "bowl" && class_id != "large_round" && p_center_base.z() <= static_cast<float>(z_filter_height + 0.03) && allow_adjust) {
            // base Z in patch frame
            Eigen::Isometry3f P_T_B = B_T_P.inverse();
            Eigen::Vector3f z_base_in_P = P_T_B.linear() * Eigen::Vector3f::UnitZ();
            Eigen::Vector3f z_P = Eigen::Vector3f::UnitZ();
            Eigen::Vector3f v_proj_P = z_base_in_P - z_base_in_P.dot(z_P) * z_P; // projection onto plane
            float vnorm = v_proj_P.norm();
            RCLCPP_DEBUG(logger, "[sample_poses_from_patch] z_base_in_P=(%.3f,%.3f,%.3f) v_proj_norm=%.6f", z_base_in_P.x(), z_base_in_P.y(), z_base_in_P.z(), vnorm);
            if (vnorm > 1e-6f) {
                // Determine which single patch axis increases base Z more
                Eigen::Vector3f bx = B_T_P.linear().col(0);
                Eigen::Vector3f by = B_T_P.linear().col(1);
                float zx = bx.z();
                float zy = by.z();
                bool use_u = std::fabs(zx) >= std::fabs(zy);
                int dir_sign = use_u ? ((zx >= 0.0f) ? 1 : -1) : ((zy >= 0.0f) ? 1 : -1);
                RCLCPP_DEBUG(logger, "[sample_poses_from_patch] axis=%s zx=%.3f zy=%.3f dir=%d", use_u ? "u" : "v", zx, zy, dir_sign);

                // Compute allowable step to stay within rect bounds with margin
                const float margin = 0.05f;
                float step_bound = 0.0f;
                if (use_u) {
                    step_bound = (dir_sign > 0) ? (patch_P.rect_uv.max().x() - margin)
                                                : -(patch_P.rect_uv.min().x() + margin);
                } else {
                    step_bound = (dir_sign > 0) ? (patch_P.rect_uv.max().y() - margin)
                                                : -(patch_P.rect_uv.min().y() + margin);
                }
                float step = std::max(0.0f, step_bound);
                RCLCPP_DEBUG(logger, "[sample_poses_from_patch] computed step_bound=%.3f step=%.3f (margin=%.2f)", step_bound, step, margin);
                if (step > 1e-5f) {
                    Eigen::Vector3f delta_P = use_u ? Eigen::Vector3f(dir_sign * step, 0.0f, 0.0f)
                                                    : Eigen::Vector3f(0.0f, dir_sign * step, 0.0f);
                    B_T_P.translation() += B_T_P.linear().col(0) * delta_P.x() + B_T_P.linear().col(1) * delta_P.y();
                    RCLCPP_INFO(logger, "[sample_poses_from_patch] moved along %s by %.3f; new_base_center=(%.3f,%.3f,%.3f)",
                                use_u ? "u" : "v", dir_sign * step,
                                B_T_P.translation().x(), B_T_P.translation().y(), B_T_P.translation().z());
                } else {
                    RCLCPP_INFO(logger, "[sample_poses_from_patch] step too small; no move");
                }
            } else {
                RCLCPP_INFO(logger, "[sample_poses_from_patch] v_proj nearly zero; no move");
            }
        } else {
            if (!(class_id != "bowl" && class_id != "large_round")) {
                RCLCPP_INFO(logger, "[sample_poses_from_patch] class '%s' excluded from upslope adjustment", class_id.c_str());
            } else if (p_center_base.z() > static_cast<float>(z_filter_height + 0.03)) {
                RCLCPP_INFO(logger, "[sample_poses_from_patch] center above threshold; no move");
            } else if (!allow_adjust) {
                RCLCPP_INFO(logger, "[sample_poses_from_patch] plane angle %.2f < %.1f deg; no upslope adjustment", angle_deg, angle_thresh_deg);
            }
        }
    }

    // Base-frame alignment for approach flipping and x-axis seeding
    {
        // Flip approach if pointing up in base (ensure suction approaches downward in base)
        Eigen::Vector3f z_axis = B_T_P.linear().col(2);
        if (z_axis.z() > 0.0f) {
            z_axis = -z_axis;
        }
        // Re-seed patch X to align with base X as much as possible without changing Z
        Eigen::Vector3f base_x = Eigen::Vector3f::UnitX();
        Eigen::Vector3f x_seed = base_x - base_x.dot(z_axis) * z_axis;
        float nx = x_seed.norm();
        if (nx < 1e-6f) {
            // Degenerate: pick any orthogonal vector
            x_seed = (std::fabs(z_axis.x()) < 0.9f ? Eigen::Vector3f::UnitX() : Eigen::Vector3f::UnitY()).cross(z_axis);
        }
        x_seed.normalize();
        Eigen::Vector3f y_seed = z_axis.cross(x_seed).normalized();
        // Orthonormalize to be safe
        x_seed = (x_seed - x_seed.dot(z_axis) * z_axis).normalized();
        y_seed = z_axis.cross(x_seed).normalized();
        B_T_P.linear().col(0) = x_seed;
        B_T_P.linear().col(1) = y_seed;
        B_T_P.linear().col(2) = z_axis;
        // RCLCPP_INFO(logger, "[sample_poses_from_patch] seed dot(base_x, x_seed)=%.3f, z_axis_z=%.3f", static_cast<double>(base_x.dot(x_seed)), static_cast<double>(z_axis.z()));
    }

    // Precisely rotate around local Z so that local X is parallel to base X
    {
        Eigen::Matrix3f R = B_T_P.linear();
        Eigen::Vector3f x_curr = R.col(0);
        Eigen::Vector3f z_curr = R.col(2);
        Eigen::Vector3f bx = Eigen::Vector3f::UnitX();
        Eigen::Vector3f bx_proj = bx - bx.dot(z_curr) * z_curr;
        float n = bx_proj.norm();
        if (n > 1e-6f) {
            bx_proj /= n;
            float dotv = std::clamp(x_curr.dot(bx_proj), -1.0f, 1.0f);
            Eigen::Vector3f crossv = x_curr.cross(bx_proj);
            float sinv = z_curr.dot(crossv);
            float alpha = std::atan2(sinv, dotv);
            Eigen::AngleAxisf yaw_align(alpha, Eigen::Vector3f::UnitZ());
            B_T_P = B_T_P * yaw_align;
            RCLCPP_DEBUG(logger, "[sample_poses_from_patch] yaw_align=%.3f deg", static_cast<double>(alpha * 180.0f / static_cast<float>(M_PI)));
        } else {
            RCLCPP_DEBUG(logger, "[sample_poses_from_patch] bx_proj degenerate; skip yaw align");
        }
    }

    // Align around patch Z to explore orientations
    for (int i = 0; i < 8; ++i) {
        float angle = i * static_cast<float>(M_PI) / 4.0f;
        Eigen::AngleAxisf yaw(angle, Eigen::Vector3f::UnitZ());
        Eigen::Isometry3f B_T_Pi = B_T_P * yaw;
        Eigen::Quaternionf q(B_T_Pi.linear());
        geometry_msgs::msg::Pose pose;
        pose.position.x = B_T_Pi.translation().x();
        pose.position.y = B_T_Pi.translation().y();
        pose.position.z = B_T_Pi.translation().z();
        pose.orientation.x = q.x();
        pose.orientation.y = q.y();
        pose.orientation.z = q.z();
        pose.orientation.w = q.w();
        poses.poses.push_back(pose);
    }
    return poses;
}

// Fallback to plane segmentation if FP fails
geometry_msgs::msg::PoseArray compute_grasps(const sensor_msgs::msg::Image::ConstSharedPtr &msg,
                                             const vision_msgs::msg::BoundingBox2D &bbox,
                                             const std::string &base_frame,
                                             const std::string &camera_frame,
                                             double fx, double fy, double cx, double cy,
                                             double z_filter_height,
                                             rclcpp::Logger logger,
                                             tf2_ros::Buffer &tf_buffer,
                                             rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr inlier_cloud_pub,
                                             rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr image_pub,
                                             const std::string &class_id)
{
    SurfacePatch patch = segment_plane_patch(msg, bbox, camera_frame, base_frame, tf_buffer, fx, fy, cx, cy, z_filter_height, logger, inlier_cloud_pub);
    // Debug visualization: show depth image with projected patch center
    try {
        cv_bridge::CvImagePtr cv_ptr = cv_bridge::toCvCopy(msg, msg->encoding);
        cv::Mat vis_img;
        cv::normalize(cv_ptr->image, vis_img, 0, 255, cv::NORM_MINMAX);
        vis_img.convertTo(vis_img, CV_8U);
        cv::cvtColor(vis_img, vis_img, cv::COLOR_GRAY2BGR);
        Eigen::Vector3f c_cam = patch.F_T_P.translation();
        if (c_cam.z() > 1e-6f) {
            int u = static_cast<int>((static_cast<double>(c_cam.x()) * fx / static_cast<double>(c_cam.z())) + cx);
            int v = static_cast<int>((static_cast<double>(c_cam.y()) * fy / static_cast<double>(c_cam.z())) + cy);
            if (u >= 0 && u < vis_img.cols && v >= 0 && v < vis_img.rows) {
                cv::circle(vis_img, cv::Point(u, v), 4, cv::Scalar(0, 255, 0), -1);
            }
        }
        if (image_pub) {
            cv_bridge::CvImage vis;
            vis.header = msg->header;
            vis.encoding = "bgr8";
            vis.image = vis_img;
            image_pub->publish(*vis.toImageMsg());
        }
    } catch (const std::exception &e) {
        RCLCPP_DEBUG(logger, "[compute_grasps] debug image publish skipped: %s", e.what());
    }
    return sample_poses_from_patch(patch, base_frame, tf_buffer, logger, z_filter_height, class_id);
}

} // namespace grasp_tracker


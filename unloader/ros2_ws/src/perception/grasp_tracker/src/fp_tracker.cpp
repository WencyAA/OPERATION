#include <grasp_tracker/fp_tracker.hpp>
#include <tf2_eigen/tf2_eigen.hpp>

namespace grasp_tracker
{

void FpViz::publishFoundationPoseVisualization(const Eigen::Matrix4f &out_pose,
                                               const std_msgs::msg::Header &header,
                                               const std::string &camera_frame,
                                               const std::shared_ptr<detection_6d::BaseMeshLoader> &chosen_loader) const
{
    if (!fp_marker_pub_ || !fp_axes_pub_ || !chosen_loader) {
        return;
    }

    Eigen::Matrix4f draw_pose = detection_6d::ConvertPoseMesh2BBox(out_pose, chosen_loader);
    const Eigen::Vector3f dimension = chosen_loader->GetObjectDimension();

    visualization_msgs::msg::Marker m;
    m.header = header;
    m.header.frame_id = camera_frame;
    m.ns = "foundationpose_bbox";
    m.id = 0;
    m.type = visualization_msgs::msg::Marker::CUBE;
    m.action = visualization_msgs::msg::Marker::ADD;
    {
        Eigen::Quaternionf q_draw(draw_pose.block<3,3>(0,0));
        m.pose.position.x = static_cast<double>(draw_pose(0,3));
        m.pose.position.y = static_cast<double>(draw_pose(1,3));
        m.pose.position.z = static_cast<double>(draw_pose(2,3));
        m.pose.orientation.x = static_cast<double>(q_draw.x());
        m.pose.orientation.y = static_cast<double>(q_draw.y());
        m.pose.orientation.z = static_cast<double>(q_draw.z());
        m.pose.orientation.w = static_cast<double>(q_draw.w());
    }
    m.scale.x = static_cast<double>(dimension(0));
    m.scale.y = static_cast<double>(dimension(1));
    m.scale.z = static_cast<double>(dimension(2));
    m.color.r = 0.0;
    m.color.g = 0.0;
    m.color.b = 1.0;
    m.color.a = 0.5;
    fp_marker_pub_->publish(m);

    const double axis_len_m = 0.15;
    const double shaft_d = 0.01;
    const double head_d = 0.025;

    auto make_arrow = [&](int id,
                          const geometry_msgs::msg::Pose &pose,
                          float r, float g, float b) {
        visualization_msgs::msg::Marker am;
        am.header = header;
        am.header.frame_id = camera_frame;
        am.ns = "foundationpose_axes";
        am.id = id;
        am.type = visualization_msgs::msg::Marker::ARROW;
        am.action = visualization_msgs::msg::Marker::ADD;
        am.pose = pose;
        am.scale.x = axis_len_m;
        am.scale.y = shaft_d;
        am.scale.z = head_d;
        am.color.r = r; am.color.g = g; am.color.b = b; am.color.a = 1.0f;
        return am;
    };

    geometry_msgs::msg::Pose base_pose;
    Eigen::Quaterniond qd(Eigen::Matrix3d(out_pose.block<3,3>(0,0).cast<double>()));
    base_pose.orientation = tf2::toMsg(qd);
    base_pose.position.x = static_cast<double>(out_pose(0,3));
    base_pose.position.y = static_cast<double>(out_pose(1,3));
    base_pose.position.z = static_cast<double>(out_pose(2,3));

    auto rotated = [&](const Eigen::Quaterniond &dq) {
        geometry_msgs::msg::Pose p = base_pose;
        Eigen::Quaterniond qb;
        tf2::fromMsg(base_pose.orientation, qb);
        p.orientation = tf2::toMsg(qb * dq);
        return p;
    };

    geometry_msgs::msg::Pose pose_x = base_pose;
    geometry_msgs::msg::Pose pose_y = rotated(Eigen::Quaterniond(Eigen::AngleAxisd(M_PI/2.0, Eigen::Vector3d::UnitZ())));
    geometry_msgs::msg::Pose pose_z = rotated(Eigen::Quaterniond(Eigen::AngleAxisd(-M_PI/2.0, Eigen::Vector3d::UnitY())));

    visualization_msgs::msg::MarkerArray marr;
    marr.markers.push_back(make_arrow(0, pose_x, 1,0,0));
    marr.markers.push_back(make_arrow(1, pose_y, 0,1,0));
    marr.markers.push_back(make_arrow(2, pose_z, 0,0,1));
    fp_axes_pub_->publish(marr);
}

} // namespace grasp_tracker


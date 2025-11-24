#include <grasp_tracker/viz.hpp>

namespace grasp_tracker
{

void publish_candidate_markers(const geometry_msgs::msg::PoseArray &poses,
                               const rclcpp::Publisher<visualization_msgs::msg::MarkerArray>::SharedPtr &pub,
                               const std::string &ns)
{
    if (!pub) return;
    visualization_msgs::msg::MarkerArray arr;
    int id = 0;
    for (const auto &p : poses.poses) {
        visualization_msgs::msg::Marker m;
        m.header = poses.header;
        m.ns = ns;
        m.id = id++;
        m.type = visualization_msgs::msg::Marker::ARROW;
        m.action = visualization_msgs::msg::Marker::ADD;
        m.pose = p;
        m.scale.x = 0.1; // length
        m.scale.y = 0.01; // shaft
        m.scale.z = 0.02; // head
        m.color.r = 1.0; m.color.g = 0.5; m.color.b = 0.0; m.color.a = 0.9;
        arr.markers.push_back(m);
    }
    pub->publish(arr);
}

} // namespace grasp_tracker


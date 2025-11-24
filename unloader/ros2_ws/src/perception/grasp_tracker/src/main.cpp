#include <rclcpp/rclcpp.hpp>

std::shared_ptr<rclcpp::Node> make_grasp_tracker_node();

int main(int argc, char **argv)
{
    rclcpp::init(argc, argv);
    rclcpp::spin(make_grasp_tracker_node());
    rclcpp::shutdown();
    return 0;
}


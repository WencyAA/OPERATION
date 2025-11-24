#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Image, PointCloud2
from geometry_msgs.msg import PoseStamped
from cv_bridge import CvBridge
import cv2
import numpy as np
import sensor_msgs_py.point_cloud2 as pc2

class BottleDetector(Node):
    def __init__(self):
        super().__init__('bottle_detector')
        self.bridge = CvBridge()
        self.image_sub = self.create_subscription(Image, '/camera/camera/color/image_raw', self.image_callback, 10)
        self.pointcloud_sub = self.create_subscription(PointCloud2, '/camera/camera/depth/color/points', self.pointcloud_callback, 10)
        self.pose_pub = self.create_publisher(PoseStamped, '/bottle_pose', 10)
        self.pointcloud_data = None
        self.headless = False  # Run in headless mode

    def image_callback(self, msg):
        # Convert ROS image to OpenCV
        frame = self.bridge.imgmsg_to_cv2(msg, desired_encoding='bgr8')

        # Process image to detect bottles
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        blurred = cv2.GaussianBlur(gray, (5, 5), 0)
        circles = cv2.HoughCircles(blurred, cv2.HOUGH_GRADIENT, dp=1.2, minDist=50, param1=100, param2=30, minRadius=10, maxRadius=30)

        if circles is not None:
            circles = np.round(circles[0, :]).astype("int")

            for (x, y, r) in circles:
                # Draw circle and center (for visualization, not headless)
                if not self.headless:
                    cv2.circle(frame, (x, y), r, (0, 255, 0), 2)
                    cv2.rectangle(frame, (x - 5, y - 5), (x + 5, y + 5), (0, 128, 255), -1)

                # Get 3D point of the bottle using the corresponding point cloud
                self.get_3d_point(x, y)

        # Display detected bottles (only if not headless)
        if not self.headless:
            cv2.imshow("Bottle Detection", frame)
            cv2.waitKey(1)

    def pointcloud_callback(self, msg):
        # Store point cloud data
        self.pointcloud_data = msg

    def get_3d_point(self, x, y):
        if self.pointcloud_data:
            # Convert point cloud to a numpy array for easier access
            pc_array = np.array(list(pc2.read_points(self.pointcloud_data, skip_nans=True, field_names=("x", "y", "z"))))

            # Find the closest point in the point cloud to the pixel (x, y)
            if len(pc_array) > 0:
                # TODO: Take the first valid point for now (can implement better logic later)
                point_x, point_y, point_z = pc_array[0]

                # Create a PoseStamped message and publish it
                pose_stamped_msg = PoseStamped()
                pose_stamped_msg.header.stamp = self.get_clock().now().to_msg()
                pose_stamped_msg.header.frame_id = self.pointcloud_data.header.frame_id  # Use the same frame as the point cloud

                pose_stamped_msg.pose.position.x = float(point_x)
                pose_stamped_msg.pose.position.y = float(point_y)
                pose_stamped_msg.pose.position.z = float(point_z)
                pose_stamped_msg.pose.orientation.w = 1.0  # Default orientation (no rotation)

                self.pose_pub.publish(pose_stamped_msg)
                self.get_logger().debug(f"Published Bottle 3D Pose: {pose_stamped_msg.pose.position}")

def main(args=None):
    rclpy.init(args=args)
    node = BottleDetector()
    rclpy.spin(node)
    rclpy.shutdown()

if __name__ == '__main__':
    main()

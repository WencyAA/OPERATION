#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Image
from std_msgs.msg import Float32
import numpy as np
import cv2
from cv_bridge import CvBridge

class WristViewDistanceNode(Node):
    def __init__(self):
        super().__init__('wrist_view_distance_node')
        
        # Publisher for the closest distance
        self.distance_publisher = self.create_publisher(Float32, '/wrist_view_distance', 10)
        
        # Subscriber to the depth image topic
        self.depth_subscription = self.create_subscription(
            Image,
            '/camera/camera/depth/image_rect_raw',
            self.depth_callback,
            10)
        
        # CvBridge for converting ROS images to OpenCV format
        self.bridge = CvBridge()

    def depth_callback(self, msg):
        try:
            # Convert the ROS Image message to a numpy array
            depth_image = self.bridge.imgmsg_to_cv2(msg, desired_encoding='passthrough')
            
            # Find the minimum distance in the depth image (ignoring zeros)
            min_distance = np.min(depth_image[depth_image > 0]) / 1000.0  # Convert mm to meters

            # Publish the distance
            distance_msg = Float32()
            distance_msg.data = min_distance
            self.distance_publisher.publish(distance_msg)

            self.get_logger().info(f"Published distance: {min_distance:.2f} meters")

        except Exception as e:
            self.get_logger().error(f"Failed to process depth image: {e}")

def main(args=None):
    rclpy.init(args=args)
    node = WristViewDistanceNode()
    
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()

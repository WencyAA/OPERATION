#!/usr/bin/env python3

import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Image
from std_msgs.msg import Bool
from cv_bridge import CvBridge
import cv2
import numpy as np

from move_program.constants import CONVEYOR_MOTION_THRESHOLD

class ConveyorMotionDetector(Node):
    def __init__(self):
        super().__init__('conveyor_motion_detector')
        
        # Subscriber to the infrared image topic
        self.subscription = self.create_subscription(
            Image,
            '/camera/camera_1/infra1/image_rect_raw',  # Use infrared stream
            self.image_callback,
            10)
        
        self.movement_publisher = self.create_publisher(Bool, '/conveyor_movement', 10)
        self.bridge = CvBridge()
        self.previous_frame = None
        self.movement_threshold = CONVEYOR_MOTION_THRESHOLD

    def image_callback(self, msg):
        # Convert ROS Image message to OpenCV grayscale image
        current_frame = self.bridge.imgmsg_to_cv2(msg, desired_encoding='mono8')
        
        if self.previous_frame is not None:
            # Calculate absolute difference between frames
            frame_diff = cv2.absdiff(current_frame, self.previous_frame)
            
            # Threshold the difference to detect movement areas
            _, thresh = cv2.threshold(frame_diff, 30, 255, cv2.THRESH_BINARY)
            
            # Sum up the thresholded pixels
            movement_level = np.sum(thresh) / 255
            
            # Determine if movement is detected
            movement_detected = movement_level > self.movement_threshold
            
            # Publish movement detection result as True (movement) or False (stationary)
            movement_msg = Bool()
            movement_msg.data = bool(movement_detected)
            self.movement_publisher.publish(movement_msg)
        
        # Update previous frame
        self.previous_frame = current_frame


def main(args=None):
    rclpy.init(args=args)
    movement_detector = ConveyorMotionDetector()
    rclpy.spin(movement_detector)
    movement_detector.destroy_node()
    rclpy.shutdown()

if __name__ == '__main__':
    main()

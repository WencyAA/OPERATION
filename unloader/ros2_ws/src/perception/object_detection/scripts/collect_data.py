#!/usr/bin/env python3

import os
from datetime import datetime

import cv2
import numpy as np
import rclpy
from rclpy.node import Node
from sensor_msgs.msg import Image
from cv_bridge import CvBridge


class SaveOnKeypress(Node):
    def __init__(self):
        super().__init__('save_on_keypress')

        self.declare_parameter('topic', '/camera/camera/color/image_raw')           # image topic name
        self.declare_parameter('out_dir', '/ml_ws/images')         # save directory
        self.declare_parameter('headless', False)                  # run without display window

        topic     = self.get_parameter('topic').get_parameter_value().string_value
        out_dir   = self.get_parameter('out_dir').get_parameter_value().string_value
        headless  = self.get_parameter('headless').get_parameter_value().bool_value
        os.makedirs(out_dir, exist_ok=True)

        self.bridge   = CvBridge()
        self.out_dir  = out_dir
        self.headless = headless
        self.last_img = None        # store latest frame for saving

        # Subscribe
        self.create_subscription(Image, topic, self.image_cb, 10)
        self.get_logger().info(f'Listening on {topic}; press “s” in the window to save frames to {out_dir}/')

        # Timer to keep the OpenCV window responsive
        self.create_timer(0.03, self.key_poll)

    def image_cb(self, msg: Image):
        try:
            cv_img = self.bridge.imgmsg_to_cv2(msg, desired_encoding='bgr8')
        except Exception as e:
            self.get_logger().error(f'CvBridge conversion failed: {e}')
            return

        self.last_img = cv_img
        
        if not self.headless:
            cv2.imshow('live', cv_img)
        else:
            # In headless mode, save every frame automatically
            ts   = datetime.now().isoformat(timespec='milliseconds').replace(':', '-')
            name = os.path.join(self.out_dir, f'{ts}.jpg')
            cv2.imwrite(name, cv_img)
            self.get_logger().info(f'Saved {name}')

    def key_poll(self):
        """Called at ~30 Hz to process keyboard events and save on ‘s’."""
        key = cv2.waitKey(1) & 0xFF
        if key == ord('s') and self.last_img is not None:
            ts   = datetime.now().isoformat(timespec='milliseconds').replace(':', '-')
            name = os.path.join(self.out_dir, f'{ts}.jpg')
            cv2.imwrite(name, self.last_img)
            self.get_logger().info(f'Saved {name}')
        elif key == ord('q'):
            # Optional: allow quitting with ‘q’
            rclpy.shutdown()

    def destroy_node(self):
        if not self.headless:
            cv2.destroyAllWindows()
        super().destroy_node()


def main():
    rclpy.init()
    node = SaveOnKeypress()
    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
import rclpy
from rclpy.node import Node
from std_msgs.msg import String, Float32MultiArray
from sensor_msgs.msg import Joy  # <-- Import Joy messages

class BBoxRepublisherNode(Node):
    def __init__(self):
        super().__init__('bbox_republisher')

        # ---------------------------
        # 1) BBox Sub/Pub
        # ---------------------------
        self.subscription = self.create_subscription(
            Float32MultiArray,
            '/detected_dish_bbox',
            self.bbox_callback,
            10  # QoS profile depth for reliability
        )
        self.subscription  # Prevent unused variable warning

        self.publisher_ = self.create_publisher(
            Float32MultiArray,
            '/detected_dish_bounding_box',
            10
        )

        # ---------------------------
        # 2) Workspace Pixels Sub/Pub
        # ---------------------------
        self.last_workspace_pixels = None

        self.region_subscription = self.create_subscription(
            String,
            '/workspace_pixels',
            self.workspace_callback,
            10
        )

        self.region_publisher_ = self.create_publisher(
            Float32MultiArray,
            '/user_defined_workspace_pixels',
            10
        )

        # ---------------------------
        # 3) Joy Sub/Pub (Relay)
        # ---------------------------
        self.joy_subscription = self.create_subscription(
            Joy,
            '/joy',
            self.joy_callback,
            10  # or your preferred QoS depth
        )
        self.joy_publisher_ = self.create_publisher(
            Joy,
            '/data_collection/joy',
            10
        )

        self.get_logger().info("Bounding Box & Joy Republisher Node Initialized.")

    def bbox_callback(self, msg: Float32MultiArray):
        if len(msg.data) == 4:
            x, y, w, h = msg.data
            self.get_logger().debug(f"Received bbox: [x={x}, y={y}, w={w}, h={h}]")
            self.publisher_.publish(msg)
            self.get_logger().debug("Republished bbox to /detected_dish_bounding_box")
        else:
            self.get_logger().warn("Received bounding box with unexpected size! Ignoring...")

    def workspace_callback(self, msg: String):
        if msg.data != 'null' and ', ' in msg.data:
            try:
                pixel_values = [float(value.strip()) for value in msg.data.split(',')]
                # Only republish if the values have changed
                if self.last_workspace_pixels != pixel_values:
                    self.get_logger().info(f"Workspace_pixels changed: {pixel_values}")

                    workspace_msg = Float32MultiArray()
                    workspace_msg.data = pixel_values
                    self.region_publisher_.publish(workspace_msg)
                    self.get_logger().info("Republished updated workspace_pixels.")

                    self.last_workspace_pixels = pixel_values
            except ValueError as e:
                self.get_logger().error(f"Error parsing workspace_pixels: {e}")
        else:
            self.get_logger().warn("Received invalid or empty workspace_pixels message. Setting empty workspace...")
            workspace_msg = Float32MultiArray()
            workspace_msg.data = []
            self.region_publisher_.publish(workspace_msg)

    def joy_callback(self, msg: Joy):
        """Forward the /joy message to /data_collection/joy."""
        self.get_logger().debug(f"Received Joy message: {msg}")
        self.joy_publisher_.publish(msg)
        self.get_logger().debug("Republished Joy to /data_collection/joy")

def main(args=None):
    rclpy.init(args=args)
    node = BBoxRepublisherNode()

    try:
        rclpy.spin(node)
    except KeyboardInterrupt:
        node.get_logger().info("Node shutting down.")
    finally:
        node.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()

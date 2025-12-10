#!/usr/bin/env python3
"""
Drawer Manager Node

This node is like a microservice that:
1. Subscribes to /placement_event (listens for when robot places items)
2. Tracks how many items are in each drawer
3. Publishes /drawer_status (broadcasts current drawer state)

Think of it like:
- Input: POST /api/placement (item placed)
- State: In-memory counter per drawer
- Output: GET /api/drawers (current status) - but push-based via ROS topics
"""

import rclpy
from rclpy.node import Node
from move_program_interfaces.msg import (
    DrawerStatus,
    DrawerArrayStatus,
    PlacementEvent
)
from std_msgs.msg import Header
import yaml
import os
from ament_index_python.packages import get_package_share_directory

class DrawerManager(Node):
    """
    Drawer Manager - Tracks drawer fullness and publishes status
    """

    def __init__(self):
        super().__init__('drawer_manager')

        self.get_logger().info('🚀 Starting Drawer Manager...')

        # Load bin configuration (like loading a JSON config file)
        try:
            config_path = os.path.join(
                get_package_share_directory('manipulation_bt'),
                'config', 'bin_positions.yaml'
            )
            with open(config_path) as f:
                raw_config = yaml.safe_load(f)

            self.get_logger().info(f'✅ Loaded config from: {config_path}')
            
            # 🔧 FIX: Extract nested parameters
            # The YAML has structure: manipulation_bt_node → ros__parameters → {objects, bins}
            if 'manipulation_bt_node' in raw_config:
                if 'ros__parameters' in raw_config['manipulation_bt_node']:
                    config = raw_config['manipulation_bt_node']['ros__parameters']
                else:
                    config = raw_config['manipulation_bt_node']
            else:
                # Fallback: assume flat structure
                config = raw_config
            
            self.get_logger().debug(f'📄 Config structure: {config.keys()}')
            
        except Exception as e:
            self.get_logger().error(f'❌ Failed to load config: {e}')
            raise

        # Build object to drawer mapping from config
        self.object_to_drawer = config.get('objects', {})
        self.bin_names = list(config.get('bins', {}).keys())

        self.get_logger().info(f'📦 Found {len(self.bin_names)} bins')
        self.get_logger().info(f'🏷️  Object mapping: {self.object_to_drawer}')

        # Get drawer capacity from parameter (like env variables)
        self.declare_parameter('drawer_capacity', 20)
        self.capacity = self.get_parameter('drawer_capacity').value
        self.get_logger().info(f'📊 Drawer capacity set to: {self.capacity}')

        # Initialize drawer state (like initializing a database)
        # Structure: { drawer_id: { bin_name, object_type, count, capacity } }
        self.drawer_state = {}
        for i, bin_name in enumerate(self.bin_names, start=1):
            self.drawer_state[i] = {
                'bin_name': bin_name,
                'object_type': self._get_object_for_bin(bin_name),
                'count': 0,
                'capacity': self.capacity
            }

        self.get_logger().info(f'🗄️  Initialized {len(self.drawer_state)} drawers')

        # Create publisher for drawer status (like setting up a WebSocket broadcast)
        self.status_pub = self.create_publisher(
            DrawerArrayStatus,
            '/drawer_status',
            10  # Queue size (how many messages to buffer)
        )
        self.get_logger().info('📡 Publishing to: /drawer_status')

        # Create subscriber for placement events (like setting up an Express route)
        self.placement_sub = self.create_subscription(
            PlacementEvent,
            '/placement_event',
            self.placement_callback,  # This is called when message arrives
            10
        )
        self.get_logger().info('👂 Listening to: /placement_event')

        # Create timer to publish status every second (like setInterval in JS)
        self.timer = self.create_timer(1.0, self.publish_status)

        self.get_logger().info('✨ Drawer Manager ready!')

    def _get_object_for_bin(self, bin_name):
        """
        Get the object type assigned to this bin
        Like: Object.entries(mapping).find(([obj, bin]) => bin === bin_name)
        """
        for obj_type, assigned_bin in self.object_to_drawer.items():
            if assigned_bin == bin_name:
                return obj_type
        return 'unknown'

    def _get_drawer_id_for_object(self, object_type):
        """
        Get drawer ID for an object type
        Like finding array index in JavaScript
        """
        if object_type not in self.object_to_drawer:
            return None

        bin_name = self.object_to_drawer[object_type]
        try:
            return self.bin_names.index(bin_name) + 1  # +1 because drawers start at 1
        except ValueError:
            return None

    def placement_callback(self, msg: PlacementEvent):
        """
        Handle placement event (like an Express route handler)
        This is called every time the robot places (or tries to place) an item

        msg = {
            object_type: 'small_plate',
            drawer_id: 7,
            success: true,
            failure_reason: ''
        }
        """
        drawer_id = msg.drawer_id

        # Validate drawer ID
        if drawer_id not in self.drawer_state:
            self.get_logger().warn(f'⚠️  Unknown drawer ID: {drawer_id}')
            return

        if msg.success:
            # Increment count on successful placement
            self.drawer_state[drawer_id]['count'] += 1

            count = self.drawer_state[drawer_id]['count']
            capacity = self.drawer_state[drawer_id]['capacity']
            percent = (count / capacity) * 100

            self.get_logger().info(
                f"✅ Placed {msg.object_type} in drawer {drawer_id}. "
                f"Count: {count}/{capacity} ({percent:.1f}%)"
            )

            # Check if drawer is getting full
            if count >= capacity:
                self.get_logger().warn(f'🚨 Drawer {drawer_id} is FULL!')
            elif count >= capacity * 0.8:
                self.get_logger().warn(f'⚠️  Drawer {drawer_id} is getting full ({percent:.1f}%)')

        else:
            # Log failure but don't change count
            self.get_logger().warn(
                f"❌ Placement FAILED for {msg.object_type} in drawer {drawer_id}: "
                f"{msg.failure_reason}"
            )

        # Immediately publish updated status
        self.publish_status()

    def publish_status(self):
        """
        Publish current drawer status to /drawer_status topic
        Like: io.emit('drawer_status', data) in Socket.io
        """
        # Create message
        msg = DrawerArrayStatus()
        msg.header = Header()
        msg.header.stamp = self.get_clock().now().to_msg()
        msg.header.frame_id = 'base_link'

        # Add each drawer's status
        msg.drawers = []
        for drawer_id, state in self.drawer_state.items():
            drawer_msg = DrawerStatus()
            drawer_msg.drawer_id = drawer_id
            drawer_msg.object_type = state['object_type']
            drawer_msg.item_count = state['count']
            drawer_msg.capacity = state['capacity']
            drawer_msg.fullness_percent = (state['count'] / state['capacity']) * 100

            # Determine status based on fullness
            if state['count'] == 0:
                drawer_msg.status = 'empty'
            elif state['count'] >= state['capacity']:
                drawer_msg.status = 'full'
            elif state['count'] >= state['capacity'] * 0.8:
                drawer_msg.status = 'near_full'
            else:
                drawer_msg.status = 'ok'

            msg.drawers.append(drawer_msg)

        # Publish (broadcast to all subscribers)
        self.status_pub.publish(msg)

def main(args=None):
    """Main entry point"""
    rclpy.init(args=args)
    node = DrawerManager()

    try:
        rclpy.spin(node)  # Keep running (like app.listen() in Express)
    except KeyboardInterrupt:
        pass
    finally:
        node.destroy_node()
        rclpy.shutdown()

if __name__ == '__main__':
    main()
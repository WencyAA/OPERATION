import os
import yaml
import sys
import logging

import numpy as np
from scipy.spatial.transform import Rotation as R

from dataclasses import dataclass
from enum import Enum

# Import constants from constants.py
from move_program.constants import (
    HOME_POSE,
    RIGHT_INTERMEDIATE_POSITION,
    LEFT_INTERMEDIATE_POSITION,
    MIN_INTERMEDIATE_HEIGHT,
    MIN_MOVE_TO_HEIGHT,
    XARM_COLLISION_SENSITIVITY,
    BIN_1, BIN_2, BIN_3, BIN_4, BIN_5, BIN_6, BIN_7, BIN_8, BIN_DROPOFF_POSES,
    JAM_CONVEYOR_PRE_PICK,
    JAM_CONVEYOR_PRE_PLACE,
    SUCTION_THRESHOLD,
    MOVETO_SPEED,
    CONVEYOR_OFFSET_X_PIXEL,
    CONVEYOR_OFFSET_Y_PIXEL,
    CONVEYOR_OFFSET_X_MM,
    CONVEYOR_OFFSET_Y_MM,
    CONVEYOR_SPEED,
    POSITION_LIMITS,
    ORIENTATION_LIMITS,
    CONVEYOR_MOTION_THRESHOLD,
    MIN_ANGLE_FOR_HOME_WAYPOINT,
    ROBOT_POSE_CONFIG
)

# Define base workspace directory
BASE_WS_DIR = '/ws'

# Add path to xArm-Python-SDK
# sys.path.append(os.path.join(BASE_WS_DIR, 'xArm-Python-SDK'))
from xarm import XArmAPI

# Configure logging
logging.basicConfig(level=logging.INFO, format='%(asctime)s - %(levelname)s - %(message)s')
logger = logging.getLogger(__name__)

ip = os.getenv('ROBOT_IP')


# Define the possible states using Enum
class State(Enum):
    READY = "ready"
    PRE_PICK = "pre_pick"
    PICKED = "picked"
    PRE_PLACE = "pre_place"


@dataclass
class XArmConfig:
    """
    Configuration class for some (not all!) xArm7/control parameters. The important ones are here.
    You can or should change most of these to your liking, potentially with the exception of tcp_maxacc
    
    :config_param tcp_maxacc: TCP (Tool Center Point, i.e., end effector) maximum acceleration
    :config_param position_gain: Increasing this value makes the position gain increase
    :config_param orientation_gain: Increasing this value makes the orientation gain increase
    :config_param alpha: This is a pseudo-smoothing factor
    :config_param control_loop_rate: Self-descriptive
    :config verbose: Helpful debugging / checking print steps
    """
    tcp_maxacc: int
    position_gain: float
    orientation_gain: float
    alpha: float
    control_loop_rate: int
    verbose: bool

# Load XArmConfig from YAML
xarm_config_params = ROBOT_POSE_CONFIG.get('xarm_config', {})
xarm_config = XArmConfig(**xarm_config_params)


def yaw_from_euler(euler):
    """Calculate yaw (rotation about Z-axis) from euler angles."""
    _, _, yaw = euler
    return yaw

def angle_diff(angle1, angle2):
    """Calculate the smallest difference between two angles."""
    diff = (angle1 - angle2 + np.pi) % (2 * np.pi) - np.pi
    return abs(diff)

def normalize_angle(angle):
    """
    Normalizes an angle to be within the range of -pi to pi.
    """
    return (angle + np.pi) % (2 * np.pi) - np.pi


def is_between(start_pos, middle_pos, end_pos):
    """
    Checks if middle_pos is between start_pos and end_pos in a linear sense.
    """
    start_pos, middle_pos, end_pos = np.array(start_pos), np.array(middle_pos), np.array(end_pos)
    vec_start_end = end_pos - start_pos
    vec_start_middle = middle_pos - start_pos
    projection = np.dot(vec_start_middle, vec_start_end) / np.dot(vec_start_end, vec_start_end)
    return 0 < projection < 1


# Helper function to calculate the angle between two (x, y) vectors
def calculate_angle_between_vectors(vec1, vec2):
    # Normalize the vectors to ensure the angle calculation is correct
    unit_vec1 = vec1 / np.linalg.norm(vec1)
    unit_vec2 = vec2 / np.linalg.norm(vec2)
    
    # Compute the dot product and clip it to avoid rounding issues outside [-1, 1]
    dot_product = np.clip(np.dot(unit_vec1, unit_vec2), -1.0, 1.0)
    
    # Calculate the angle in radians and convert to degrees
    angle = np.arccos(dot_product) * (180 / np.pi)
    return angle


class XarmEnv:
    def __init__(self):

    
        self.xarm_cfg = xarm_config

        self.arm = XArmAPI(ip)
        self.arm.set_self_collision_detection(True)

        self.connect_to_arm()

        # This may be unsafe
        self.reset()

        self.go_home()

    def motion_enable(self, **kwargs):
        return self.arm.motion_enable(**kwargs)

    def connect_to_arm(self, retry_delay=2):
        """Tries to connect to the xArm, retrying infinitely."""
        retry_count = 0
        while True:
            try:
                self.arm.connect()
                if self.arm.connected:
                    logger.info(f"Successfully connected to xArm at {ip}")
                    break
            except Exception as e:
                retry_count += 1
                logger.error(f"Failed to connect to xArm: {e}. Retrying ({retry_count})...")
                time.sleep(retry_delay)

    def go_home(self):
        # self.arm.set_servo_angle(angle=[0, 0, -3, 20, 0, 70], speed=50, wait=True)
        # self.arm.set_servo_angle(servo_id=2, angle=-40)
        # self.arm.set_servo_angle(servo_id=1, angle=0, wait=True)
        self.move_to_goal(**HOME_POSE)

    def get_position(self, **kwargs):
        """
        Gets the current position of the robot's end-effector.
        Returns a tuple containing (position, orientation).
        """
        return self.arm.get_position(**kwargs)

    def set_position(self, position, orientation, **kwargs):
        """
        Sets the position and orientation of the robot's end-effector.

        :param position: A list or array of x, y, z coordinates.
        :param orientation: A list or array of roll, pitch, yaw angles.
        """
        return self.arm.set_position(*position, *orientation, **kwargs)

    def set_servo_cartesian(self, position, orientation, **kwargs):
        """
        Wrapper for set_servo_cartesian.

        :param position: A list or array of x, y, z coordinates.
        :param orientation: A list or array of roll, pitch, yaw angles.
        """
        target_pose = np.concatenate((position, orientation))
        return self.arm.set_servo_cartesian(target_pose, **kwargs)

    def emergency_stop(self):
        return self.arm.emergency_stop()

    def reset(self):
        """Resets the xArm to a known safe state."""
        try:
            logger.info("Resetting robot state and clearing errors.")

            # Clear errors and warnings
            self.arm.clean_error()
            self.arm.clean_warn()

            # Enable motion for the robot arm
            ret = self.arm.motion_enable(enable=True)
            if ret != 0:
                logger.error(f"Error in motion_enable: {ret}")
                return

            # Set TCP max acceleration
            self.arm.set_tcp_maxacc(self.xarm_cfg.tcp_maxacc)

            # Set mode and state for the robot arm
            ret = self.arm.set_mode(0)
            if ret != 0:
                logger.error(f"Error in set_mode (initial): {ret}")
                return

            ret = self.arm.set_state(state=0)
            if ret != 0:
                logger.error(f"Error in set_state (initial): {ret}")
                return

            # Set mode to serve motion mode
            ret = self.arm.set_mode(1)
            if ret != 0:
                logger.error(f"Error in set_mode (serve motion): {ret}")
                return

            # Set state to sport (ready) state
            ret = self.arm.set_state(0)
            if ret != 0:
                logger.error(f"Error in set_state (sport): {ret}")
                return

            # Get the current state of the robot
            ret, state = self.arm.get_state()
            if ret != 0:
                logger.error(f"Error getting robot state: {ret}")
                return

            if state != 0:
                logger.error(f"Robot is not ready to move. Current state: {state}")
            else:
                logger.info(f"Robot is ready to move. Current state: {state}")

        except Exception as e:
            logger.error(f"Unexpected error during reset: {str(e)}")

    def pose_ee(self):
        _, pose = self.arm.get_position(is_radian=False)
        current_position = np.array(pose[:3])
        current_orientation = np.array(pose[3:])
        return current_position, current_orientation

    def move_to_ee_pose(self,position,orientation):
        #ret = self.arm.set_servo_cartesian(np.concatenate((position, orientation)), is_radian=False, speed=1, wait=True)
        ret = self.arm.set_position(x=position[0], y=position[1], z=position[2], roll=orientation[0], pitch=orientation[1], yaw=orientation[2], speed=MOVETO_SPEED, is_radian=False, wait=True)
        #print(f"Return value from set_servo_cartesian: {ret}")
        return ret

    def _try_add_intermediate_waypoint(self, ee_pos_desired):
        """
        Adds intermediate waypoints based on position and orientation.
        """
        ee_pos, ee_euler = self.pose_ee()
        current_yaw = normalize_angle(yaw_from_euler(ee_euler))
        base_joint_angle = self.get_joint_angles()[0]  # Get the base joint angle

        # Define intermediate waypoints and their yaw angles
        right_wp = np.array(RIGHT_INTERMEDIATE_POSITION['pos'])
        left_wp = np.array(LEFT_INTERMEDIATE_POSITION['pos'])
        home_pos = np.array(HOME_POSE['pos'])

        # Determine if an intermediate waypoint is needed
        intermediate_wp = None
        if ee_pos[0] * ee_pos_desired[0] < 0 and abs(base_joint_angle % 360 - 180) > 10:  # X-coordinate sign flip
            if base_joint_angle <= 0:
                intermediate_wp = right_wp
                logger.info("Adding intermediate RIGHT waypoint")
            else:
                intermediate_wp = left_wp
                logger.info("Adding intermediate LEFT waypoint")

            # Move to the intermediate waypoint if set
            self.move_to_ee_pose(intermediate_wp, ee_euler)

        # default to current ee_pos if no intermediate waypoint is added
        intermediate_wp = ee_pos if intermediate_wp is None else intermediate_wp

        # if gripper on the conveyor side and then there is a sign flip in Y
        # then we need to add home pose
        if intermediate_wp[0] > 0 and intermediate_wp[1]*ee_pos_desired[1] < 0:
            # Extract the (x, y) components of current and desired poses
            current_xy = np.array([intermediate_wp[0], intermediate_wp[1]])
            desired_xy = np.array([ee_pos_desired[0], ee_pos_desired[1]])
            
            # Calculate the angle between the current and desired (x, y) vectors
            angle_difference = calculate_angle_between_vectors(current_xy, desired_xy)

            # Check if the angle difference exceeds MIN_ANGLE_FOR_HOME_WAYPOINT
            if abs(angle_difference) > MIN_ANGLE_FOR_HOME_WAYPOINT:
                logger.info("Adding intermediate HOME waypoint")
                self.move_to_ee_pose(home_pos, ee_euler)

        # Move to the final goal position
        self.move_to_ee_pose(ee_pos_desired, ee_euler)

    def get_joint_angles(self):
        return self.arm.get_servo_angle()[1]

    def move_to_bin(self, bin_id):
        bin_id = int(bin_id)
        logger.info(f'Moving to bin {bin_id}')
        bin_pose = BIN_DROPOFF_POSES[bin_id]
        self.move_to_goal(**bin_pose)

    def move_to_jam(self, state=State.READY):
        if state == State.READY:
            logger.info("State is READY. Moving to PRE_PICK.")
            self.move_to_goal(**JAM_CONVEYOR_PRE_PICK)
            return State.PRE_PICK

        elif state == State.PICKED:
            logger.info("State is PICKED. Moving to PRE_PLACE.")
            self.move_to_goal(**JAM_CONVEYOR_PRE_PLACE)
            return State.PRE_PLACE

        else:
            logger.warning(f"Unhandled state: {state}")
            return state  # Return the current state if no action is taken

    def move_to_goal(self, pos, euler=None):
        """Move the robot to the desired pose."""
        self.arm.set_mode(0)
        self.arm.set_state(state=0)

        # set guardrail to prevent lowering further than MIN_MOVE_TO_HEIGHT to prevent colliding with 
        # the teeth on the dishwashing machine conveyor
        ee_pos_desired = pos
        ee_pos_desired[2] = max(ee_pos_desired[2], MIN_MOVE_TO_HEIGHT)
        logger.info(f'Moving to goal {ee_pos_desired}')

        # TODO: clean up the following lift_up function and call self.lift_up()
        # Get the current end-effector pose
        ee_pos, ee_euler = self.pose_ee()

        # default ee_euler_desired to current euler angle if not specified
        ee_euler_desired = ee_euler if euler is None else euler

        # Create a new intermediate lift position by lifting the current end-effector position
        current_lift_pos = ee_pos.copy()
        current_lift_pos[2] = max(current_lift_pos[2], MIN_INTERMEDIATE_HEIGHT)

        # Move to intermediate lift position otherwise we could run into drawers, or 
        self.move_to_ee_pose(current_lift_pos, ee_euler)

        # Add intermediate waypoints if necessary
        self._try_add_intermediate_waypoint(ee_pos_desired)

        # Move to the desired end-effector position
        self.move_to_ee_pose(ee_pos_desired, ee_euler_desired)

        # TODO: figure out a better way for this - if we teleop right after move_to_goal,
        # it won't move due to mismatching modes.
        # self.reset()


class SharedXarmEnv:
    """Singleton class to manage a shared instance of XarmEnv."""
    _instance = None

    @staticmethod
    def get_instance():
        """Get the shared instance of XarmEnv."""
        if SharedXarmEnv._instance is None:
            SharedXarmEnv._instance = XarmEnv()
        return SharedXarmEnv._instance

# Initialize the shared instance when the module is imported
robot_instance = SharedXarmEnv.get_instance()

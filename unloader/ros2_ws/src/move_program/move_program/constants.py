import os
import yaml
import sys
import logging

import os
from ament_index_python.packages import get_package_share_directory

# Define base workspace directory
BASE_WS_DIR = '/ws'

# Configure logging
logging.basicConfig(level=logging.INFO, format='%(asctime)s - %(levelname)s - %(message)s')
logger = logging.getLogger(__name__)

# Define the path to the YAML configuration file
CONFIG_FILE_PATH = os.path.join(
    get_package_share_directory('move_program'),
    'config',
    'pose_config.yaml'
)

# Load pose configuration
def load_pose_config(config_file=CONFIG_FILE_PATH):
    try:
        with open(config_file, 'r') as file:
            return yaml.safe_load(file)
    except FileNotFoundError:
        logger.error(f"Configuration file not found at {config_file}")
        sys.exit(1)
    except yaml.YAMLError as exc:
        logger.error(f"Error parsing YAML file: {exc}")
        sys.exit(1)

# Load the pose configuration once
ROBOT_POSE_CONFIG = load_pose_config()

# Constants extracted from the configuration file
HOME_POSE = ROBOT_POSE_CONFIG.get('home_pose')
RIGHT_INTERMEDIATE_POSITION = ROBOT_POSE_CONFIG.get('right_intermediate_position')
LEFT_INTERMEDIATE_POSITION = ROBOT_POSE_CONFIG.get('left_intermediate_position')
MIN_INTERMEDIATE_HEIGHT = ROBOT_POSE_CONFIG.get('min_intermediate_height')
MIN_MOVE_TO_HEIGHT = ROBOT_POSE_CONFIG.get('min_move_to_height')
XARM_COLLISION_SENSITIVITY = ROBOT_POSE_CONFIG.get('xarm_collision_sensitivity')

# Bin locations
BIN_1 = ROBOT_POSE_CONFIG.get('left_bin_1')
BIN_2 = ROBOT_POSE_CONFIG.get('left_bin_2')
BIN_3 = ROBOT_POSE_CONFIG.get('right_bin_2')
BIN_4 = ROBOT_POSE_CONFIG.get('right_bin_1')
BIN_5 = ROBOT_POSE_CONFIG.get('left_bin_3')
BIN_6 = ROBOT_POSE_CONFIG.get('center')
BIN_7 = ROBOT_POSE_CONFIG.get('right_bin_3')
BIN_8 = ROBOT_POSE_CONFIG.get('right_bin_4')  # used for storing chipped/dirty dishes
BIN_DROPOFF_POSES = [BIN_1, BIN_2, BIN_3, BIN_4, BIN_5, BIN_6, BIN_7, BIN_8]

# Jam conveyor poses
JAM_CONVEYOR_PRE_PICK = ROBOT_POSE_CONFIG.get('jam_conveyor_pre_pick')
JAM_CONVEYOR_PRE_PLACE = ROBOT_POSE_CONFIG.get('jam_conveyor_pre_place')

# Thresholds and speeds
SUCTION_THRESHOLD = ROBOT_POSE_CONFIG.get('SUCTION_THRESHOLD')
MOVETO_SPEED = ROBOT_POSE_CONFIG.get('xarm_moveto_speed')

# Conveyor offsets
CONVEYOR_OFFSET_X_PIXEL = ROBOT_POSE_CONFIG.get('conveyor_offset_x_pixel')
CONVEYOR_OFFSET_Y_PIXEL = ROBOT_POSE_CONFIG.get('conveyor_offset_y_pixel')
CONVEYOR_OFFSET_X_MM = ROBOT_POSE_CONFIG.get('conveyor_offset_x_mm')
CONVEYOR_OFFSET_Y_MM = ROBOT_POSE_CONFIG.get('conveyor_offset_y_mm')

# Conveyor speed and limits
CONVEYOR_SPEED = ROBOT_POSE_CONFIG.get('conveyor_speed')
POSITION_LIMITS = ROBOT_POSE_CONFIG.get('position_limits')
ORIENTATION_LIMITS = ROBOT_POSE_CONFIG.get('orientation_limits')
CONVEYOR_MOTION_THRESHOLD = ROBOT_POSE_CONFIG.get('conveyor_motion_threshold')

MIN_ANGLE_FOR_HOME_WAYPOINT = ROBOT_POSE_CONFIG.get('min_angle_for_home_wp')
